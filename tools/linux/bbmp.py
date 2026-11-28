#!/usr/bin/env python3
"""Beasts & Bumpkins multiplayer - minimal launcher for Linux (Wine).

Does what the Windows launchers do, from the command line:
  - writes mp_session.ini for the network module (dsound.dll);
  - installs the map into save slot 10 (savegam9.sav) and restores the slot afterwards;
  - for guests, downloads the map from the host first;
  - starts BEASTS.EXE with Wine, telling Wine to load the module (WINEDLLOVERRIDES="dsound=n,b");
  - copies the end-of-game report to mp_tools/resultats.

Examples:
  bbmp.py maps                                   # list the maps of the game folder
  bbmp.py host "4 joueurs - Les iles.MIS" --villages h,h,o,a --mode versus
  bbmp.py join 192.168.1.20                      # join a host (port 47621 by default)
  bbmp.py solo "my map.MIS"                      # play a map alone

The game folder is found automatically when this script is in <game>/mp_tools/linux or
<game>/mp_tools; otherwise give it with --game. Wine and its prefix come from the usual
variables (WINEPREFIX...); use --wine to run another command (e.g. a Proton or Lutris wine).
"""
import argparse, binascii, os, re, shlex, shutil, socket, struct, subprocess, sys, time

PORT = 47621
PROTOCOL = 31            # must match BB_VERSION of dsound.dll

class BBError(Exception):
    """Problem to show to the player (the command line prints it, the window shows it)."""
SLOT = 'savegam9.sav'    # save slot 10 of the game


# ------------------------------------------------------------------ language
def detect_lang(tools_dir):
    try:
        with open(os.path.join(tools_dir, 'lang.cfg')) as f:
            v = f.readline().strip().lower()
            if v in ('en', 'fr'):
                return v
    except OSError:
        pass
    env = os.environ.get('LC_ALL') or os.environ.get('LC_MESSAGES') or os.environ.get('LANG') or ''
    return 'fr' if env.lower().startswith('fr') else 'en'

LANG = 'en'
def T(fr, en):
    return en if LANG == 'en' else fr


# ------------------------------------------------------------------ game folder
def find_game_dir(arg):
    if arg:
        cands = [arg]
    else:
        here = os.path.dirname(os.path.abspath(__file__))
        cands = [os.path.dirname(os.path.dirname(here)), os.path.dirname(here), os.getcwd()]
    for d in cands:
        exe = find_file(d, 'BEASTS.EXE')
        if exe:
            return os.path.abspath(d), exe
    raise BBError(T("BEASTS.EXE introuvable. Indiquez le dossier du jeu.",
                    "BEASTS.EXE not found. Choose the game folder."))

def find_file(d, name):
    """Case-insensitive lookup (Linux file systems are case-sensitive, the game is not)."""
    try:
        for f in os.listdir(d):
            if f.lower() == name.lower():
                return os.path.join(d, f)
    except OSError:
        pass
    return None

def maps_dir(game):
    for n in ('maps', 'cartes'):
        p = find_file(game, n)
        if p and os.path.isdir(p):
            return p
    p = os.path.join(game, 'maps')
    os.makedirs(p, exist_ok=True)
    return p


# ------------------------------------------------------------------ maps
def unrle(b, o, length, n):
    d = bytearray(n); i, k, end = o, 0, o + length
    while k < n and i < end:
        x = b[i]; i += 1
        if x:
            d[k] = x; k += 1
        else:
            k += b[i]; i += 1
    return d

def map_info(b):
    """(name, number of villages) of a .MIS file; villages = players 1..4 in a row with an ownership flag."""
    if len(b) < 80 or not b.startswith(b'MAPV1.2'):
        return None
    name = b[8:72].split(b'\0')[0].decode('cp1252', 'replace')
    try:
        o = 72; h = b[o + 1]; o += 2
        for _ in range(h):
            o += 4 + struct.unpack_from('<I', b, o)[0]
        o += 8; n = struct.unpack_from('<I', b, o)[0]; o += 4
        flags = [0] * 5
        for _ in range(n):
            present = b[o]; o += 1
            if not present:
                continue
            L = struct.unpack_from('<I', b, o)[0]; o += 4
            d = unrle(b, o, L, 0x13A); o += L
            if struct.unpack_from('<I', d, 0xEC)[0]:
                o += d[0xF0]
            if d[0xD4] == 0x62:
                o += 0x20
            if struct.unpack_from('<I', d, 0x38)[0]:
                o += 2
            if d[0xD4] == 98 and d[0xF7] < 5:
                flags[d[0xF7]] += 1
        v = 0
        while v < 4 and flags[v]:
            v += 1
        return name, v
    except (IndexError, struct.error):
        return name, 4

def map_picture(b):
    """Terrain, roads and owned objects of a .MIS file, for the preview: (tiles, roads, objects[x, y, owner, type])."""
    tiles = bytearray(192 * 192); roads = bytearray(192 * 192); objs = []
    try:
        o = 72; w, h = b[o], b[o + 1]; o += 2
        for y in range(h):
            L = struct.unpack_from('<I', b, o)[0]; o += 4
            row = unrle(b, o, L, w * 12); o += L
            if y < 192:
                tiles[y * 192:y * 192 + min(w, 192)] = row[0:min(w, 192) * 12:12]
                roads[y * 192:y * 192 + min(w, 192)] = row[1:min(w, 192) * 12:12]
        o += 8; n = struct.unpack_from('<I', b, o)[0]; o += 4
        for _ in range(n):
            present = b[o]; o += 1
            if not present:
                continue
            L = struct.unpack_from('<I', b, o)[0]; o += 4
            d = unrle(b, o, L, 0x13A); o += L
            if struct.unpack_from('<I', d, 0xEC)[0]:
                o += d[0xF0]
            if d[0xD4] == 0x62:
                o += 0x20
            if struct.unpack_from('<I', d, 0x38)[0]:
                o += 2
            objs.append((d[0xD8], d[0xD9], d[0xF7], d[0xD4]))
    except (IndexError, struct.error):
        pass
    return tiles, roads, objs

PLAYER_COLOURS = [(230, 50, 50), (60, 110, 255), (50, 200, 50), (255, 200, 50)]

def ground_colour(t):
    """Same families of ground as the preview of the Map Workshop and of the Windows launchers."""
    if t in (6, 7): return (52, 88, 170)
    if 10 <= t <= 26: return (150, 170, 190)
    if t in (200, 201): return (28, 82, 36)
    if 202 <= t <= 217: return (54, 110, 56)
    if 227 <= t <= 231: return (120, 118, 112)
    if 98 <= t <= 113: return (160, 158, 150)
    if 53 <= t <= 58 or 81 <= t <= 96: return (150, 190, 95)
    if t == 131 or 115 <= t <= 130: return (185, 120, 60)
    if 63 <= t <= 79: return (215, 195, 130)
    return (110, 170, 80)

def map_ppm(b):
    """192 x 192 picture of the map (binary PPM) and the flags of the villages [(x, y, owner)]."""
    tiles, roads, objs = map_picture(b)
    px = bytearray(192 * 192 * 3)
    for i in range(192 * 192):
        c = (154, 143, 122) if roads[i] else ground_colour(tiles[i])
        px[i * 3:i * 3 + 3] = bytes(c)
    flags = []
    for x, y, ow, t in objs:
        if ow < 4 and x < 192 and y < 192:
            k = PLAYER_COLOURS[ow]; i = (y * 192 + x) * 3
            px[i:i + 3] = bytes(((k[0] + 255) // 2, (k[1] + 255) // 2, (k[2] + 255) // 2))
            if t == 98:
                flags.append((x, y, ow))
    return b'P6 192 192 255\n' + bytes(px), flags

def list_maps(mdir):
    out = []
    for f in sorted(os.listdir(mdir), key=lambda f: -os.path.getmtime(os.path.join(mdir, f))):
        if f.startswith('_') or not f.lower().endswith(('.mis', '.sav')):
            continue
        with open(os.path.join(mdir, f), 'rb') as fh:
            info = map_info(fh.read())
        if info:
            out.append((f, info[0], info[1]))
    return out

def resolve_map(mdir, name):
    p = name if os.path.isfile(name) else os.path.join(mdir, name)
    if not os.path.isfile(p):
        hits = [f for f, n, v in list_maps(mdir) if name.lower() in (f.lower(), n.lower())]
        if not hits:
            raise BBError(T(f"Carte introuvable : {name}", f"Map not found: {name}"))
        p = os.path.join(mdir, hits[0])
    return os.path.abspath(p)


# ------------------------------------------------------------------ map download (guests)
def recv_exact(s, n):
    b = b''
    while len(b) < n:
        r = s.recv(n - len(b))
        if not r:
            raise IOError(T("Connexion fermée par l'hôte", "Connection closed by the host"))
        b += r
    return b

def fetch_map(host, port, name):
    """Same exchange as the Windows launchers: HELLO, then WELCOME (type 2) and MAP (type 3)."""
    s = socket.create_connection((host, port), timeout=5)
    s.settimeout(15)
    p = bytearray(43)
    struct.pack_into('<IH', p, 0, 0x504D4242, PROTOCOL)
    nm = name.encode('ascii', 'replace')[:31]
    p[7:7 + len(nm)] = nm
    s.sendall(struct.pack('<IB', len(p) + 1, 1) + bytes(p))
    seats = mode = 0; mapname = ''; data = None
    for _ in range(2):
        ln, typ = struct.unpack('<IB', recv_exact(s, 5))
        ln -= 1
        if ln < 0 or ln > 16 << 20:
            raise IOError(T("Réponse invalide de l'hôte", "Invalid answer from the host"))
        d = recv_exact(s, ln)
        if typ == 8:
            raise IOError(T("Refusé par l'hôte : ", "Refused by the host: ") + d.decode('ascii', 'replace'))
        if typ == 2:
            seats, mode = d[1], d[7]
            mapname = d[16:80].split(b'\0')[0].decode('cp1252', 'replace')
        elif typ == 3:
            data = d
    s.close()
    if data is None:
        raise IOError(T("L'hôte n'a pas envoyé de carte", "The host did not send a map"))
    return data, mapname, seats, mode


# ------------------------------------------------------------------ slot, session, Wine
class Slot:
    def __init__(self, game, mdir):
        self.slot = os.path.join(game, SLOT)
        self.backup = os.path.join(mdir, '_original_savegam9.sav')
        self.marker = os.path.join(mdir, '_carte_installee.txt')
    def restore(self):
        if not os.path.exists(self.marker):
            return
        if os.path.exists(self.backup):
            shutil.copyfile(self.backup, self.slot); os.remove(self.backup)
        elif os.path.exists(self.slot):
            os.remove(self.slot)
        os.remove(self.marker)
    def install(self, path, label):
        if os.path.exists(self.slot):
            shutil.copyfile(self.slot, self.backup)
        with open(self.marker, 'w', encoding='utf-8') as f:
            f.write(label)
        shutil.copyfile(path, self.slot)

def win_rel(game, path):
    """Path of a file of the game folder as the game sees it (relative, with backslashes)."""
    return os.path.relpath(path, game).replace('/', '\\')

def write_session(game, lines):
    with open(os.path.join(game, 'mp_session.ini'), 'w', encoding='ascii', errors='replace', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n')

def install_dll(game, tools):
    src = find_file(tools, 'dsound.dll')
    if not src:
        raise BBError(T("dsound.dll manque dans le dossier mp_tools.", "dsound.dll is missing from the mp_tools folder."))
    dst = os.path.join(game, 'dsound.dll')
    if not os.path.exists(dst) or open(src, 'rb').read() != open(dst, 'rb').read():
        shutil.copyfile(src, dst)

def game_running():
    """A process whose program or argument is BEASTS.EXE (Wine shows Windows programs this way)."""
    me = os.getpid()
    for pid in os.listdir('/proc'):
        if not pid.isdigit() or int(pid) == me:
            continue
        try:
            with open(f'/proc/{pid}/cmdline', 'rb') as f:
                args = f.read().split(b'\0')
        except OSError:
            continue
        if any(x.replace(b'\\', b'/').rsplit(b'/', 1)[-1].lower() == b'beasts.exe' for x in args[:2]):
            return True
    return False

REG_KEY = r'HKEY_CURRENT_USER\Software\Worldweaver Productions\Beasts and Bumpkins'
def game_language(game):
    """Language number of the installed speech/text files (speech0.box -> 0)."""
    for n in sorted(os.listdir(game)):
        m = re.fullmatch(r'(?:speech|mistext)(\d)\.box', n.lower())
        if m:
            return int(m.group(1))
    return 0

def write_registry(game, wine, env, say=print):
    r"""The game reads where its files are from the registry, as written by its Windows installer:
    the full path of each .BOX file (Video = ...\video.box) and the game folder (Working, CD).
    Without them it looks for everything on D:\ (the CD) and stops: the keys are written into the Wine
    prefix before each launch, pointing at the game folder (drive Z: = the Linux root in Wine)."""
    winpath = 'Z:' + os.path.abspath(game).replace('/', '\\').rstrip('\\') + '\\'
    lang = game_language(game)
    vals = {'Speech': f'speech{lang}.box', 'Video': 'video.box', 'Missions': 'missions.box',
            'MissionText': f'mistext{lang}.box', 'Audio': 'audio.box', 'Misc': 'misc.box',
            'Working': '', 'CD': ''}
    q = lambda v: '"' + v.replace('\\', '\\\\') + '"'
    drive, sub = winpath[:2], winpath[2:]
    lines = ['REGEDIT4', '', '[' + REG_KEY + ']']
    lines += [f'"{k}"={q(winpath + (find_file(game, f) and os.path.basename(find_file(game, f)) or f))}'
              for k, f in vals.items()]
    lines += [f'"InstallDrive"={q(drive)}', f'"InstallDir"={q(sub)}', '"Link"=""',
              '"Installed"=dword:00000001', f'"Language"=dword:{lang:08x}']
    reg = os.path.join(game, 'mp_registry.reg')
    with open(reg, 'w', encoding='ascii', errors='replace', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n\n')
    try:
        subprocess.run(shlex.split(wine) + ['regedit', '/S', 'mp_registry.reg'], cwd=game, env=env,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        say(T("Registre de Wine : dossiers du jeu -> ", "Wine registry: game folders -> ") + winpath)
    except (OSError, subprocess.SubprocessError) as e:
        say(T("Registre de Wine non écrit : ", "Wine registry not written: ") + str(e))

def run_game(game, exe, wine, wine_ddraw=False, say=print):
    env = dict(os.environ)
    ov = ['dsound=n,b']
    if find_file(game, 'ddraw.dll') and not wine_ddraw:   # DirectDraw wrapper shipped with the game (cnc-ddraw...)
        ov.append('ddraw=n,b')
    if env.get('WINEDLLOVERRIDES'):
        ov.append(env['WINEDLLOVERRIDES'])
    env['WINEDLLOVERRIDES'] = ';'.join(ov)
    cmd = shlex.split(wine) + [os.path.basename(exe)]
    if not shutil.which(cmd[0]) and not os.path.isfile(cmd[0]):
        raise BBError(T(f"Commande introuvable : {cmd[0]} (installez Wine, ou indiquez une autre commande)",
                        f"Command not found: {cmd[0]} (install Wine, or give another command)"))
    write_registry(game, wine, env, say)
    say(T("Lancement : ", "Starting: ") + 'WINEDLLOVERRIDES="%s" %s' % (env['WINEDLLOVERRIDES'], ' '.join(cmd)))
    t0 = time.time()
    try:
        code = subprocess.run(cmd, cwd=game, env=env).returncode
    except FileNotFoundError:
        raise BBError(T(f"Commande introuvable : {cmd[0]} (installez Wine, ou indiquez une autre commande)",
                        f"Command not found: {cmd[0]} (install Wine, or give another command)"))
    try:
        with open(os.path.join(game, 'mp_log.txt'), 'a', encoding='latin-1') as f:
            f.write(T("lanceur linux : jeu ferme apres %d s, code de sortie %d\r\n",
                      "linux launcher: game closed after %d s, exit code %d\r\n") % (time.time() - t0, code))
    except OSError:
        pass
    return t0

def save_results(game, tools, t0, say=print):
    rep = os.path.join(game, 'mp_resultats.html')
    if os.path.exists(rep) and os.path.getmtime(rep) >= t0:
        d = os.path.join(tools, 'resultats'); os.makedirs(d, exist_ok=True)
        dst = os.path.join(d, time.strftime('partie_%Y-%m-%d_%H-%M.html'))
        shutil.copyfile(rep, dst)
        st = os.path.join(game, 'mp_stats.txt')
        if os.path.exists(st):
            shutil.copyfile(st, dst[:-5] + '.txt')
        say(T("Résultats : ", "Results: ") + dst)
        return dst


# ------------------------------------------------------------------ preparing a game (shared by the window and the command line)
def local_address():
    try:
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.connect(('192.0.2.1', 9))   # no packet is sent
        ip = u.getsockname()[0]; u.close(); return ip
    except OSError:
        return ''

def clean_name(name):
    return ''.join(c for c in name if 32 <= ord(c) < 127).strip()[:31] or T('Joueur', 'Player')

def reset(game, mdir):
    """Leftovers of an interrupted game: restore the slot, remove the session."""
    if game_running():
        raise BBError(T("Le jeu est déjà lancé. Fermez-le d'abord.", "The game is already running. Close it first."))
    slot = Slot(game, mdir); slot.restore()
    sess = os.path.join(game, 'mp_session.ini')
    if os.path.exists(sess):
        os.remove(sess)
    return slot

def prepare_host(game, tools, mdir, path, name, mode='versus', occ=None, teams=(0, 1, 0, 1), ai=2, delay=4,
                 port=PORT, gold='', tech='', disease='', fog=True):
    """Writes the host session and installs the map. occ: 'h', 'o' or 'a' for villages 1-4. Returns a summary."""
    slot = reset(game, mdir)
    install_dll(game, tools)
    with open(path, 'rb') as f:
        info = map_info(f.read())
    nv = info[1] if info else 4
    occ = (list(occ or ['h', 'o', 'o', 'o']) + ['o'] * 4)[:4]
    occ = [occ[i] if i < nv else 'o' for i in range(4)]
    if any(o not in ('h', 'o', 'a') for o in occ):
        raise BBError(T("Villages : h, o ou a pour chaque village", "Villages: h, o or a for each village"))
    humans = [i for i in range(4) if occ[i] == 'h']
    present = [i for i in range(nv) if occ[i] != 'a']
    teams = (list(teams) + [0] * 4)[:4]
    if not humans:
        raise BBError(T("Il faut au moins un village « Joueur humain ».", "At least one village must be a 'Human player'."))
    if len(present) < 2:
        raise BBError(T("Il faut au moins deux villages dans la partie (humains ou ordinateur).",
                        "The game needs at least two villages (human or computer)."))
    if mode == 'teams' and len({teams[i] for i in present}) < 2:
        raise BBError(T("En mode équipes, les villages présents doivent former au moins deux équipes.",
                        "In teams mode, the villages present must form at least two teams."))
    players = humans + [i for i in range(4) if i not in humans]
    write_session(game, [
        f'lang={LANG}', 'role=host', f'port={port}', f'name={clean_name(name)}', f'seats={len(humans)}',
        'mode=' + {'teams': 'equipes'}.get(mode, mode), f'delay={delay}', 'players=' + ','.join(map(str, players)),
        'villages=' + ','.join(occ), 'teams=' + ','.join(map(str, teams)), f'ai={ai}', 'map=' + win_rel(game, path),
        f'slot={SLOT}', f'disease={disease or "carte"}', f'gold={gold or "carte"}', f'tech={tech or "carte"}',
        'fow=' + ('1' if fog else '0')])
    slot.install(path, os.path.basename(path))
    mname = info[0] if info else os.path.basename(path)
    nai = sum(1 for i in present if occ[i] == 'o')
    txt = T(f"Vous hébergez « {mname} » ({ {'teams': 'équipes'}.get(mode, mode) }, {len(humans)} joueur(s) humain(s)"
            + (f", {nai} village(s) de l'ordinateur" if nai else '') + f"), port {port}.",
            f"You are hosting '{mname}' ({mode}, {len(humans)} human player(s)"
            + (f", {nai} computer village(s)" if nai else '') + f"), port {port}.")
    ip = local_address()
    if ip and len(humans) > 1:
        txt += '\n' + T("Adresse à donner aux autres joueurs : ", "Address to give to the other players: ") + ip
    return slot, txt

def prepare_join(game, tools, mdir, address, name):
    """Downloads the map from the host, writes the guest session and installs the map. Returns a summary."""
    slot = reset(game, mdir)
    install_dll(game, tools)
    host, _, port = address.strip().partition(':')
    if not host:
        raise BBError(T("Indiquez l'adresse de l'hôte.", "Enter the host's address."))
    try:
        port = int(port or PORT)
        data, mapname, seats, mode = fetch_map(host, port, clean_name(name))
    except (OSError, IOError, ValueError) as e:
        raise BBError(T(f"Impossible de préparer la partie : {e}\nL'hôte a-t-il déjà lancé le jeu ? L'adresse est-elle juste ?",
                        f"Cannot prepare the game: {e}\nHas the host already started the game? Is the address right?"))
    path = os.path.join(mdir, '_reseau_derniere_carte.MIS')
    with open(path, 'wb') as f:
        f.write(data)
    crc = binascii.crc32(data) & 0xFFFFFFFF
    write_session(game, [f'lang={LANG}', 'role=client', f'host={host}', f'port={port}', f'name={clean_name(name)}',
                         f'mapcrc={crc:08x}', f'slot={SLOT}'])
    slot.install(path, '_reseau_derniere_carte.MIS')
    m = min(mode, 2)
    return slot, T(f"Carte reçue de l'hôte : « {mapname} » ({['versus', 'coop', 'équipes'][m]}, {seats} joueurs).",
                   f"Map received from the host: '{mapname}' ({['versus', 'coop', 'teams'][m]}, {seats} players).")

def prepare_solo(game, mdir, path):
    slot = reset(game, mdir)
    slot.install(path, os.path.basename(path))
    return slot, T("Carte installée : dans le jeu, « Charger une partie », emplacement 10.",
                   "Map installed: in the game, 'Load game', slot 10.")

def finish(game, slot):
    slot.restore()
    sess = os.path.join(game, 'mp_session.ini')
    if os.path.exists(sess):
        os.remove(sess)

NETWORK_NOTE = None
def network_note():
    return T("Le jeu charge la carte tout seul ; la partie démarre quand tous les joueurs l'ont chargée. Ne sauvegardez pas en réseau.",
             "The game loads the map by itself; the game starts when all players have loaded it. Do not save during a network game.")


# ------------------------------------------------------------------ command line
def main():
    global LANG
    # options communes, acceptées avant ou après la commande
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument('--game', default=argparse.SUPPRESS, help='game folder (contains BEASTS.EXE)')
    common.add_argument('--wine', default=argparse.SUPPRESS, help='command that runs Windows programs (default: wine, or $BB_WINE)')
    common.add_argument('--lang', choices=['en', 'fr'], default=argparse.SUPPRESS, help='language of the messages (default: mp_tools/lang.cfg, then $LANG)')
    common.add_argument('--name', default=argparse.SUPPRESS, help='your player name')
    common.add_argument('--wine-ddraw', action='store_true', default=argparse.SUPPRESS, help="use Wine's own DirectDraw instead of the ddraw.dll of the game folder")
    common.add_argument('--dry-run', action='store_true', default=argparse.SUPPRESS, help='prepare everything but do not start the game')
    ap = argparse.ArgumentParser(description='Beasts & Bumpkins multiplayer launcher for Linux (Wine). Without arguments, see bbmp_gui.py for the window.', parents=[common])
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('maps', help='list the maps', parents=[common])
    h = sub.add_parser('host', help='host a game', parents=[common])
    h.add_argument('map', help='map file (name in the maps folder, or a path)')
    h.add_argument('--mode', choices=['versus', 'coop', 'teams'], default='versus')
    h.add_argument('--villages', default='', help='occupant of villages 1-4: h human, o computer, a absent (e.g. h,h,o,a); village 1 is you')
    h.add_argument('--teams', default='0,1,0,1', help='team of villages 1-4 (teams mode)')
    h.add_argument('--ai', type=int, choices=range(4), default=2, help='computer level: 0 passive, 1 easy, 2 normal, 3 hard')
    h.add_argument('--delay', type=int, default=4, help='network delay in turns (4 on a LAN, 8-12 over the Internet)')
    h.add_argument('--port', type=int, default=PORT)
    h.add_argument('--gold', default='', help='starting gold (empty = as in the map)')
    h.add_argument('--tech', default='', help='technology level 1-5 (empty = as in the map)')
    h.add_argument('--disease', default='', help='disease rate in %% (empty = as in the map)')
    h.add_argument('--no-fog', action='store_true', help='disable the fog of war')
    j = sub.add_parser('join', help='join a game', parents=[common])
    j.add_argument('address', help='host address, IP or IP:port')
    s = sub.add_parser('solo', help='play a map alone (no network)', parents=[common])
    s.add_argument('map')
    a = ap.parse_args()
    for k, v in (('game', None), ('wine', os.environ.get('BB_WINE', 'wine')), ('lang', None),
                 ('name', os.environ.get('USER', 'Player')), ('dry_run', False), ('wine_ddraw', False)):
        if not hasattr(a, k):
            setattr(a, k, v)
    try:
        game, exe = find_game_dir(a.game)
        tools = find_file(game, 'mp_tools') or os.path.dirname(os.path.abspath(__file__))
        LANG = a.lang or detect_lang(tools)
        mdir = maps_dir(game)
        if a.cmd == 'maps':
            for f, n, v in list_maps(mdir):
                print(f'{v} villages  {n}  ({f})')
            return
        if a.cmd == 'solo':
            slot, txt = prepare_solo(game, mdir, resolve_map(mdir, a.map))
        elif a.cmd == 'host':
            slot, txt = prepare_host(game, tools, mdir, resolve_map(mdir, a.map), a.name, a.mode,
                                     a.villages.split(',') if a.villages else None,
                                     [int(x) for x in a.teams.split(',')], a.ai, a.delay, a.port, a.gold, a.tech, a.disease, not a.no_fog)
        else:
            slot, txt = prepare_join(game, tools, mdir, a.address, a.name)
        print(txt)
        if a.cmd != 'solo':
            print(network_note())
        try:
            if a.dry_run:
                sess = os.path.join(game, 'mp_session.ini')
                print(T("--dry-run : jeu non lancé", "--dry-run: game not started"))
                if os.path.exists(sess):
                    print(open(sess).read())
            else:
                t0 = run_game(game, exe, a.wine, a.wine_ddraw)
                save_results(game, tools, t0)
        finally:
            finish(game, slot)
    except BBError as e:
        sys.exit(str(e))

if __name__ == '__main__':
    main()
