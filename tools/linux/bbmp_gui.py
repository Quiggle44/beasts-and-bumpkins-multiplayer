#!/usr/bin/env python3
"""Beasts & Bumpkins multiplayer - launcher window for Linux (Wine).

Same work as the Windows launchers (host or join a game, play a map alone), with the same
settings. The game itself runs with Wine. All the work is done by bbmp.py, next to this file.
Needs Python 3 with Tk (package python3-tk on Debian/Ubuntu, python3-tkinter on Fedora).
"""
import json, os, queue, subprocess, sys, threading, time
import tkinter as tk
from tkinter import ttk, messagebox, filedialog

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bbmp
from bbmp import T

CFG_NAME = 'linux.cfg'


class Launcher:
    def __init__(self, root):
        self.root = root
        self.msgs = queue.Queue()
        self.running = False
        self.game = self.exe = self.tools = self.mdir = None
        self.maps = []
        self.cfg = {}
        self.find_game()
        bbmp.LANG = self.cfg.get('lang_override') or bbmp.detect_lang(self.tools or HERE)
        root.title(T('Partie multijoueur - Beasts & Bumpkins (Linux)', 'Multiplayer Game - Beasts & Bumpkins (Linux)'))
        root.minsize(900, 640)
        self.build()
        self.load_maps()
        self.root.after(150, self.poll)

    # ------------------------------------------------------------ game folder and settings
    def cfg_path(self):
        return os.path.join(self.tools or HERE, CFG_NAME)

    def find_game(self, folder=None):
        cands = [folder] if folder else []
        try:
            with open(os.path.join(os.path.dirname(HERE), CFG_NAME)) as f:
                self.cfg = json.load(f)
        except (OSError, ValueError):
            self.cfg = {}
        if not folder and self.cfg.get('game'):
            cands.append(self.cfg['game'])
        cands.append(None)
        for c in cands:
            try:
                self.game, self.exe = bbmp.find_game_dir(c)
                break
            except bbmp.BBError:
                self.game = None
        if self.game:
            self.tools = bbmp.find_file(self.game, 'mp_tools') or os.path.dirname(HERE)
            self.mdir = bbmp.maps_dir(self.game)
            try:
                with open(self.cfg_path()) as f:
                    self.cfg.update(json.load(f))
            except (OSError, ValueError):
                pass

    def save_cfg(self):
        try:
            with open(self.cfg_path(), 'w') as f:
                json.dump(self.cfg, f, indent=1)
        except OSError:
            pass

    # ------------------------------------------------------------ window
    def build(self):
        r = self.root
        pad = dict(padx=6, pady=3)
        top = ttk.Frame(r); top.pack(fill='x', padx=10, pady=(10, 4))
        ttk.Label(top, text=T('Votre nom', 'Your name')).pack(side='left')
        self.vName = tk.StringVar(value=self.cfg.get('name') or os.environ.get('USER', ''))
        ttk.Entry(top, textvariable=self.vName, width=24).pack(side='left', padx=8)
        ttk.Button(top, text='English' if bbmp.LANG == 'fr' else 'Français', command=self.switch_lang).pack(side='right')

        mid = ttk.Frame(r); mid.pack(fill='both', expand=True, padx=10)
        # cartes et aperçu
        left = ttk.LabelFrame(mid, text=T('Carte', 'Map')); left.pack(side='left', fill='both', expand=False, padx=(0, 8))
        lf = ttk.Frame(left); lf.pack(fill='x', **pad)
        self.lMaps = tk.Listbox(lf, height=7, width=46, exportselection=False)
        sb = ttk.Scrollbar(lf, orient='vertical', command=self.lMaps.yview); self.lMaps.config(yscrollcommand=sb.set)
        self.lMaps.pack(side='left', fill='both', expand=True); sb.pack(side='right', fill='y')
        self.lMaps.bind('<<ListboxSelect>>', lambda e: self.show_map())
        self.cv = tk.Canvas(left, width=288, height=288, bg='#222', highlightthickness=0); self.cv.pack(**pad)
        self.lInfo = ttk.Label(left, text='', justify='left', wraplength=300); self.lInfo.pack(anchor='w', **pad)

        # onglets
        self.nb = ttk.Notebook(mid); self.nb.pack(side='left', fill='both', expand=True)
        self.tHost = ttk.Frame(self.nb); self.tJoin = ttk.Frame(self.nb); self.tSolo = ttk.Frame(self.nb)
        self.nb.add(self.tHost, text=T('Héberger la partie', 'Host the game'))
        self.nb.add(self.tJoin, text=T('Rejoindre une partie', 'Join a game'))
        self.nb.add(self.tSolo, text=T('Jouer seul', 'Play alone'))
        self.build_host(); self.build_join(); self.build_solo()
        tabs = {'host': 0, 'join': 1, 'solo': 2}
        self.nb.select(tabs.get(self.cfg.get('tab'), 0))
        self.nb.bind('<<NotebookTabChanged>>', lambda e: self.update_state())

        # options et lancement
        bot = ttk.LabelFrame(r, text=T('Wine et dossier du jeu', 'Wine and game folder')); bot.pack(fill='x', padx=10, pady=6)
        ttk.Label(bot, text=T('Dossier du jeu', 'Game folder')).grid(row=0, column=0, sticky='w', **pad)
        self.vGame = tk.StringVar(value=self.game or '')
        ttk.Entry(bot, textvariable=self.vGame, width=60, state='readonly').grid(row=0, column=1, sticky='we', **pad)
        ttk.Button(bot, text=T('Choisir…', 'Choose…'), command=self.choose_game).grid(row=0, column=2, **pad)
        ttk.Label(bot, text=T('Commande Wine', 'Wine command')).grid(row=1, column=0, sticky='w', **pad)
        self.vWine = tk.StringVar(value=self.cfg.get('wine') or os.environ.get('BB_WINE', 'wine'))
        ttk.Entry(bot, textvariable=self.vWine, width=60).grid(row=1, column=1, sticky='we', **pad)
        self.vDdraw = tk.BooleanVar(value=bool(self.cfg.get('wine_ddraw')))
        ttk.Checkbutton(bot, text=T("DirectDraw de Wine (ignorer le ddraw.dll du jeu)", "Wine's DirectDraw (ignore the game's ddraw.dll)"),
                        variable=self.vDdraw).grid(row=1, column=2, sticky='w', **pad)
        bot.columnconfigure(1, weight=1)

        run = ttk.Frame(r); run.pack(fill='both', padx=10, pady=(0, 10))
        self.txt = tk.Text(run, height=6, wrap='word', state='disabled', relief='flat', bg=r.cget('bg'))
        self.txt.pack(side='left', fill='both', expand=True)
        bf = ttk.Frame(run); bf.pack(side='right', anchor='s')
        self.bGo = ttk.Button(bf, text=T('Lancer', 'Start'), command=self.start); self.bGo.pack(fill='x', pady=2)
        self.bRes = ttk.Button(bf, text=T('Résultats…', 'Results…'), command=self.open_results); self.bRes.pack(fill='x', pady=2)
        ttk.Button(bf, text=T('Quitter', 'Quit'), command=self.quit).pack(fill='x', pady=2)
        r.protocol('WM_DELETE_WINDOW', self.quit)
        if not self.game:
            self.say(T("BEASTS.EXE introuvable : cliquez « Choisir… » et indiquez le dossier du jeu.",
                       "BEASTS.EXE not found: click 'Choose…' and select the game folder."))

    def build_host(self):
        f = self.tHost; pad = dict(padx=6, pady=3); c = self.cfg
        def combo(row, label, values, idx, width=34):
            ttk.Label(f, text=label).grid(row=row, column=0, sticky='w', **pad)
            cb = ttk.Combobox(f, values=values, state='readonly', width=width); cb.grid(row=row, column=1, columnspan=2, sticky='w', **pad)
            cb.current(max(0, min(idx, len(values) - 1))); return cb
        self.cMode = combo(0, 'Mode', [T('Versus : chacun pour soi', 'Versus: every player for themselves'),
                                       T("Coop : tous les humains alliés contre l'ordinateur", 'Coop: all humans allied against the computer'),
                                       T('Équipes : alliances choisies ci-dessous', 'Teams: alliances chosen below')],
                           ['versus', 'coop', 'teams'].index(c.get('mode', 'versus')) if c.get('mode') in ('versus', 'coop', 'teams') else 0)
        self.cMode.bind('<<ComboboxSelected>>', lambda e: self.update_state())
        ttk.Label(f, text=T('Occupant', 'Occupant'), foreground='gray').grid(row=1, column=1, sticky='w', **pad)
        ttk.Label(f, text=T('Équipe', 'Team'), foreground='gray').grid(row=1, column=2, sticky='w', **pad)
        occ = (c.get('villages') or 'h,h,o,o').split(','); teams = (c.get('teams') or '0,1,0,1').split(',')
        self.rows = []
        for i in range(4):
            lab = ttk.Label(f, text=T('Village 1 (vous)', 'Village 1 (you)') if i == 0 else f'Village {i + 1}')
            lab.grid(row=2 + i, column=0, sticky='w', **pad)
            vals = [T('Joueur humain', 'Human player'), T('Ordinateur', 'Computer'), T('Absent (retiré)', 'Absent (removed)')]
            co = ttk.Combobox(f, values=vals[:1] if i == 0 else vals, state='readonly', width=20); co.grid(row=2 + i, column=1, sticky='w', **pad)
            o = occ[i] if i < len(occ) else 'o'
            co.current(0 if i == 0 else {'h': 0, 'o': 1, 'a': 2}.get(o, 1))
            te = ttk.Combobox(f, values=[T('Équipe', 'Team') + f' {t}' for t in range(1, 5)], state='readonly', width=10)
            te.grid(row=2 + i, column=2, sticky='w', **pad)
            te.current(int(teams[i]) if i < len(teams) and teams[i].isdigit() and int(teams[i]) < 4 else i % 2)
            co.bind('<<ComboboxSelected>>', lambda e: self.update_state())
            self.rows.append((lab, co, te))
        self.cAI = combo(6, T("Niveau de l'ordinateur", 'Computer level'),
                         [T('Passif : se défend seulement', 'Passive: only defends itself'), T('Facile', 'Easy'), 'Normal', T('Difficile', 'Hard')],
                         int(c.get('ai', 2)))
        ttk.Label(f, text=T('Délai réseau (tours)', 'Network delay (turns)')).grid(row=7, column=0, sticky='w', **pad)
        self.vDelay = tk.IntVar(value=int(c.get('delay', 4)))
        ttk.Spinbox(f, from_=2, to=20, textvariable=self.vDelay, width=6).grid(row=7, column=1, sticky='w', **pad)
        ttk.Label(f, text=T('4 = réseau local ; 8 à 12 par Internet', '4 = local network; 8 to 12 over the Internet'),
                  foreground='gray').grid(row=7, column=2, sticky='w', **pad)
        self.disVals = ['', '0', '5', '10', '20', '30', '50', '80', '100']
        self.cDis = combo(8, T('Maladies', 'Diseases'), [T('Comme la carte', 'As in the map'), T('Aucune (0 %)', 'None (0 %)')] + [f'{v} %' for v in self.disVals[2:]],
                          self.disVals.index(c.get('disease', '')) if c.get('disease', '') in self.disVals else 0, 20)
        self.goldVals = ['', '1000', '2000', '4000', '8000', '15000', '30000']
        self.cGold = combo(9, T('Or de départ', 'Starting gold'), [T('Comme la carte', 'As in the map')] + [T(f'{g} pièces', f'{g} gold') for g in self.goldVals[1:]],
                           self.goldVals.index(c.get('gold', '')) if c.get('gold', '') in self.goldVals else 0, 20)
        self.techVals = ['', '1', '2', '3', '4', '5']
        self.cTech = combo(10, T('Technologie', 'Technology'), [T('Comme la carte', 'As in the map'), '1', '2', '3', '4', '5'],
                           self.techVals.index(c.get('tech', '')) if c.get('tech', '') in self.techVals else 0, 20)
        self.vFog = tk.BooleanVar(value=c.get('fog', True))
        ttk.Checkbutton(f, text=T('Brouillard de guerre', 'Fog of war'), variable=self.vFog).grid(row=11, column=0, columnspan=3, sticky='w', **pad)
        ttk.Label(f, text='Port (TCP)').grid(row=12, column=0, sticky='w', **pad)
        self.vPort = tk.IntVar(value=int(c.get('port', bbmp.PORT)))
        ttk.Entry(f, textvariable=self.vPort, width=8).grid(row=12, column=1, sticky='w', **pad)
        ttk.Label(f, text=T("Par Internet, ouvrez ce port TCP sur votre box vers ce PC.",
                            "Over the Internet, open this TCP port on your router to this PC."),
                  foreground='gray', wraplength=420).grid(row=13, column=0, columnspan=3, sticky='w', **pad)

    def build_join(self):
        f = self.tJoin; pad = dict(padx=6, pady=6)
        ttk.Label(f, text=T("Adresse de l'hôte (IP ou IP:port)", "Host address (IP or IP:port)")).grid(row=0, column=0, sticky='w', **pad)
        self.vHost = tk.StringVar(value=self.cfg.get('host', ''))
        ttk.Entry(f, textvariable=self.vHost, width=30).grid(row=0, column=1, sticky='w', **pad)
        ttk.Label(f, text=T("L'hôte doit avoir déjà lancé le jeu. La carte est téléchargée depuis l'hôte : "
                            "la liste de gauche ne sert pas ici.",
                            "The host must have started the game already. The map is downloaded from the host: "
                            "the list on the left is not used here."),
                  wraplength=430, foreground='gray').grid(row=1, column=0, columnspan=2, sticky='w', **pad)

    def build_solo(self):
        ttk.Label(self.tSolo, text=T("Joue la carte choisie à gauche, sans réseau. Dans le jeu : « Charger une partie », emplacement 10. "
                                     "Ne sauvegardez pas dans l'emplacement 10 : il est restauré à la fermeture du jeu.",
                                     "Plays the map chosen on the left, without network. In the game: 'Load game', slot 10. "
                                     "Do not save into slot 10: it is restored when the game closes."),
                  wraplength=430, justify='left').pack(anchor='w', padx=8, pady=8)

    # ------------------------------------------------------------ maps
    def load_maps(self):
        self.lMaps.delete(0, 'end'); self.maps = []
        if not self.mdir:
            return
        for f, n, v in bbmp.list_maps(self.mdir):
            self.maps.append((f, n, v))
            self.lMaps.insert('end', f"{n}  ({f}, {v} village{'s' if v > 1 else ''})")
        if self.maps:
            names = [m[0] for m in self.maps]
            i = names.index(self.cfg['map']) if self.cfg.get('map') in names else 0
            self.lMaps.selection_set(i); self.lMaps.see(i)
        self.show_map()

    def current_map(self):
        sel = self.lMaps.curselection()
        return self.maps[sel[0]] if sel and self.maps else None

    def show_map(self):
        self.cv.delete('all'); m = self.current_map()
        if not m:
            self.lInfo.config(text=T("Aucune carte. Créez-en une avec l'Atelier de cartes (mp_tools/Map-Workshop.html).",
                                     "No map. Create one with the Map Workshop (mp_tools/Map-Workshop.html)."))
            self.update_state(); return
        path = os.path.join(self.mdir, m[0])
        with open(path, 'rb') as fh:
            b = fh.read()
        ppm, flags = bbmp.map_ppm(b)
        self.img = tk.PhotoImage(data=ppm, format='ppm').zoom(3).subsample(2)   # 192 -> 288 pixels
        self.cv.create_image(0, 0, image=self.img, anchor='nw')
        for x, y, ow in flags:
            cx, cy = x * 1.5 + 1, y * 1.5 + 1; col = '#%02x%02x%02x' % bbmp.PLAYER_COLOURS[ow]
            self.cv.create_oval(cx - 9, cy - 9, cx + 9, cy + 9, fill=col, outline='black')
            self.cv.create_text(cx, cy, text=str(ow + 1), fill='white', font=('TkDefaultFont', 9, 'bold'))
        lines = [m[1], T(f'{m[2]} villages (numérotés sur l\'aperçu)', f'{m[2]} villages (numbered on the preview)') if m[2] >= 2
                 else T(f'{m[2]} village : il en faut au moins 2 pour une partie à plusieurs.', f'{m[2]} village: a game with several players needs at least 2.')]
        try:
            with open(os.path.splitext(path)[0] + '.json', encoding='utf-8') as fh:
                fi = json.load(fh)
            if fi.get('generee'):
                lines.append(T('Générée : ', 'Generated: ') + str(fi.get('terrain', '')))
                if fi.get('symetrie'):
                    lines.append(T('Symétrie : ', 'Symmetry: ') + fi['symetrie'])
                if fi.get('equipes'):
                    eq = fi['equipes']; a = [str(i + 1) for i in range(len(eq)) if eq[i] == 0]; b2 = [str(i + 1) for i in range(len(eq)) if eq[i] != 0]
                    lines.append(T(f"Équipes : villages {' et '.join(a)} contre {' et '.join(b2)}", f"Teams: villages {' and '.join(a)} against {' and '.join(b2)}"))
                    self.apply_teams(eq)
                if fi.get('distance'):
                    lines.append(T(f"Villages voisins à {fi['distance']} cases", f"Neighbouring villages {fi['distance']} tiles apart"))
            else:
                lines.append(T("Faite à la main dans l'Atelier", 'Made by hand in the Map Workshop'))
        except (OSError, ValueError):
            pass
        lines.append(T('Enregistrée le ', 'Saved on ') + time.strftime('%Y-%m-%d %H:%M', time.localtime(os.path.getmtime(path))))
        self.lInfo.config(text='\n'.join(lines))
        self.update_state()

    def apply_teams(self, eq):
        """Team map: teams mode and alliances from the map's info sheet (still changeable)."""
        self.cMode.current(2)
        for i, (_, _, te) in enumerate(self.rows):
            if i < len(eq):
                te.current(min(3, int(eq[i])))

    def update_state(self):
        m = self.current_map(); nv = m[2] if m else 4; teams = self.cMode.current() == 2
        for i, (lab, co, te) in enumerate(self.rows):
            st = 'readonly' if i < nv else 'disabled'
            co.config(state=st); te.config(state=st if teams else 'disabled')
        tab = self.nb.index(self.nb.select())
        self.lMaps.config(state='disabled' if tab == 1 else 'normal')

    # ------------------------------------------------------------ actions
    def say(self, text):
        self.txt.config(state='normal'); self.txt.insert('end', text + '\n'); self.txt.see('end'); self.txt.config(state='disabled')

    def poll(self):
        try:
            while True:
                kind, val = self.msgs.get_nowait()
                if kind == 'say':
                    self.say(val)
                elif kind == 'error':
                    self.say(val); messagebox.showerror(self.root.title(), val)
                elif kind == 'done':
                    self.running = False; self.bGo.config(state='normal')
                    if val:
                        self.last_results = val
                        if messagebox.askyesno(self.root.title(), T('Partie terminée. Ouvrir le rapport de fin de partie ?',
                                                                     'Game over. Open the end-of-game report?')):
                            self.open_file(val)
        except queue.Empty:
            pass
        self.root.after(150, self.poll)

    def choose_game(self):
        d = filedialog.askdirectory(title=T('Dossier du jeu (avec BEASTS.EXE)', 'Game folder (with BEASTS.EXE)'))
        if not d:
            return
        self.find_game(d)
        if not self.game:
            messagebox.showerror(self.root.title(), T('BEASTS.EXE introuvable dans ce dossier.', 'BEASTS.EXE not found in this folder.'))
            return
        self.vGame.set(self.game); self.cfg['game'] = self.game
        self.save_cfg()
        self.load_maps()

    def collect(self):
        c = self.cfg
        c['name'] = self.vName.get(); c['wine'] = self.vWine.get(); c['wine_ddraw'] = self.vDdraw.get()
        c['tab'] = ['host', 'join', 'solo'][self.nb.index(self.nb.select())]
        c['mode'] = ['versus', 'coop', 'teams'][self.cMode.current()]
        c['villages'] = ','.join('h' if i == 0 else 'hoa'[co.current()] for i, (_, co, _) in enumerate(self.rows))
        c['teams'] = ','.join(str(te.current()) for _, _, te in self.rows)
        c['ai'] = self.cAI.current(); c['delay'] = int(self.vDelay.get() or 4); c['port'] = int(self.vPort.get() or bbmp.PORT)
        c['disease'] = self.disVals[self.cDis.current()]; c['gold'] = self.goldVals[self.cGold.current()]; c['tech'] = self.techVals[self.cTech.current()]
        c['fog'] = self.vFog.get(); c['host'] = self.vHost.get().strip()
        m = self.current_map()
        if m and c['tab'] != 'join':
            c['map'] = m[0]
        self.save_cfg()
        return c

    def start(self):
        if self.running:
            return
        if not self.game:
            self.choose_game()
            if not self.game:
                return
        try:
            c = self.collect()
        except (tk.TclError, ValueError):
            messagebox.showerror(self.root.title(), T('Réglage invalide (délai ou port).', 'Invalid setting (delay or port).')); return
        tab = c['tab']; m = self.current_map()
        if tab != 'join' and not m:
            messagebox.showwarning(self.root.title(), T('Choisissez une carte.', 'Choose a map.')); return
        self.running = True; self.bGo.config(state='disabled')
        threading.Thread(target=self.work, args=(tab, dict(c), m), daemon=True).start()

    def work(self, tab, c, m):
        say = lambda t: self.msgs.put(('say', t))
        slot = None; results = None
        try:
            if tab == 'host':
                slot, txt = bbmp.prepare_host(self.game, self.tools, self.mdir, os.path.join(self.mdir, m[0]), c['name'], c['mode'],
                                              c['villages'].split(','), [int(x) for x in c['teams'].split(',')], c['ai'], c['delay'],
                                              c['port'], c['gold'], c['tech'], c['disease'], c['fog'])
            elif tab == 'join':
                say(T('Connexion à l\'hôte…', 'Connecting to the host…'))
                slot, txt = bbmp.prepare_join(self.game, self.tools, self.mdir, c['host'], c['name'])
            else:
                slot, txt = bbmp.prepare_solo(self.game, self.mdir, os.path.join(self.mdir, m[0]))
            say(txt)
            if tab != 'solo':
                say(bbmp.network_note())
            t0 = bbmp.run_game(self.game, self.exe, c['wine'], c['wine_ddraw'], say=say)
            say(T('Jeu fermé.', 'Game closed.'))
            if tab != 'solo':
                results = bbmp.save_results(self.game, self.tools, t0, say=say)
        except bbmp.BBError as e:
            self.msgs.put(('error', str(e)))
        except Exception as e:                      # erreur imprévue : montrée plutôt que perdue
            self.msgs.put(('error', f'{type(e).__name__}: {e}'))
        finally:
            if slot:
                try:
                    bbmp.finish(self.game, slot)
                except OSError:
                    pass
            self.msgs.put(('done', results))

    def open_file(self, path):
        try:
            subprocess.Popen(['xdg-open', path])
        except OSError:
            self.say(path)

    def open_results(self):
        d = os.path.join(self.tools or HERE, 'resultats')
        os.makedirs(d, exist_ok=True)
        self.open_file(d)

    def switch_lang(self):
        try:
            with open(os.path.join(self.tools or HERE, 'lang.cfg'), 'w') as f:
                f.write('fr' if bbmp.LANG == 'en' else 'en')
        except OSError:
            pass
        self.collect()
        self.root.destroy()
        os.execv(sys.executable, [sys.executable] + sys.argv)

    def quit(self):
        if self.running and not messagebox.askyesno(self.root.title(), T('Le jeu est en cours. Fermer quand même le lanceur ?',
                                                                         'The game is running. Close the launcher anyway?')):
            return
        try:
            self.collect()
        except (tk.TclError, ValueError):
            pass
        self.root.destroy()


def main():
    root = tk.Tk()
    try:
        ttk.Style().theme_use('clam')
    except tk.TclError:
        pass
    Launcher(root)
    root.mainloop()

if __name__ == '__main__':
    main()
