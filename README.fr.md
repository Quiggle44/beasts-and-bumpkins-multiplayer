<p align="center"><img src="docs/images/banner.svg" alt="Beasts &amp; Bumpkins Multiplayer" width="100%"></p>

# Beasts & Bumpkins Multijoueur

Version actuelle : **Release v1.0** (affichée « RELEASE V1.0 » dans le jeu). Tous les joueurs doivent avoir la même version.

Un mode **escarmouche multijoueur** pour *Beasts & Bumpkins* (1997), avec un **éditeur de cartes** et un **générateur de cartes symétriques**.

- **Jusqu'à 4 joueurs**, chacun avec son village.
- Modes **versus**, **coop** (tous les humains contre l'ordinateur) et **équipes** (alliances au choix, discussion d'équipe).
- **Villages de l'ordinateur** à quatre niveaux.
- **Réglages choisis avant la partie** : carte, villages (humain, ordinateur ou absent), équipes, or et technologie de départ, maladies, brouillard de guerre, délai réseau.
- **Cartes personnalisées** envoyées automatiquement aux autres joueurs.
- **Réseau local ou Internet** (ouverture du port par UPnP).
- **Reprise après une coupure** : un joueur dont le jeu a planté revient dans la partie, rejouée en accéléré.
- **Rapport de fin de partie** (page HTML avec graphiques).
- **Atelier de cartes** dans le navigateur, avec les graphismes de votre propre jeu, et un générateur (11 types de terrain, 8 symétries, équipes côte à côte).
- **Français et anglais** partout : les outils suivent la langue de Windows et un bouton permet de changer.

Les fichiers du jeu ne sont **jamais modifiés** : tout se passe en mémoire, grâce à un `dsound.dll` placé à côté du jeu. Il faut votre propre exemplaire du jeu (version Windows anglaise de 1997) : aucun fichier du jeu n'est fourni.

> [!IMPORTANT]
> Il faut d'abord installer le **[patch de modernisation de Beasts and Bumpkins](https://github.com/Quiggle44/beasts-and-bumpkins-patch)**. Le module multijoueur est fait pour le `BEASTS.EXE` patché et ne fonctionne pas avec l'exécutable d'origine de 1997. Installez le patch, lancez le jeu une fois avec lui, puis ajoutez les outils multijoueur.

## Installation

1. Installez le [patch de modernisation](https://github.com/Quiggle44/beasts-and-bumpkins-patch) et vérifiez que le jeu démarre.
2. Décompressez l'archive de la version publiée **dans le dossier du jeu** (celui de `BEASTS.EXE`) : vous obtenez un dossier `mp_tools`.
3. Lancez un des lanceurs de `mp_tools` (`Multiplayer-Game.bat` en réseau local, `Online-Game.bat` par Internet, `Play-a-Map.bat` seul, `Original-Editor.bat` pour l'éditeur caché du jeu).
3. Au premier lancement, autorisez `BEASTS.EXE` dans le pare-feu de Windows.

**Sous Linux** : installez Wine et Python 3 avec Tk (`sudo apt install wine python3 python3-tk`), copiez le dossier du jeu **déjà patché** ([patch de modernisation](https://github.com/Quiggle44/beasts-and-bumpkins-patch)) avec `mp_tools`, puis lancez `mp_tools/Linux-Launcher.sh`. Il a les mêmes onglets que les lanceurs Windows (héberger, rejoindre, jouer seul) et prépare Wine pour le jeu. Les joueurs Linux et Windows peuvent jouer ensemble. Détails (en anglais) : [tools/linux/README.md](tools/linux/README.md).

Les cartes se rangent dans le dossier `maps` du jeu (`cartes` est aussi accepté). L'Atelier de cartes est `mp_tools\Map-Workshop.html` (Edge ou Chrome).

Dans le jeu : **Entrée** pour discuter, `/a message` pour son équipe, `/exclure N` (ou `/kick N`) pour que l'hôte n'attende plus le joueur N.

![Symétries du générateur](docs/images/symmetries.png)

La documentation détaillée est en anglais : [README.md](README.md) et le dossier [docs](docs).
