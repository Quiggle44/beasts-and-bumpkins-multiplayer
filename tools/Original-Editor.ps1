# Beasts & Bumpkins - lancer l'éditeur de missions d'origine (celui de Worldweaver, caché dans le jeu).
#
# - BEASTS.EXE et MISSIONS.BOX ne sont jamais modifiés : le module dsound.dll active l'éditeur
#   en mémoire, seulement pour ce lancement (fichier mp_editeur.ini, supprimé à la fermeture).
# - La carte choisie est placée dans l'emplacement de sauvegarde 10 (savegam9.sav) et chargée
#   automatiquement ; la sauvegarde d'origine de l'emplacement 10 est remise à la fermeture.
# - À la fermeture, les cartes enregistrées pendant la session (SAVE MISSION -> mN.mis, ou une
#   sauvegarde dans l'emplacement 10) peuvent être copiées dans le dossier cartes\.
#
# Utilisation : double-cliquez « Editeur-d-origine.bat » (dossier mp_tools).

. (Join-Path $PSScriptRoot 'launcher_base.ps1')   # language (T 'français' 'English') and maps folder
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

trap {
    $msg = "$($_.Exception.Message)`r`nLigne $($_.InvocationInfo.ScriptLineNumber) : $($_.InvocationInfo.Line.Trim())"
    try { Add-Content -Path (Join-Path $PSScriptRoot 'launcher_error.txt') -Value "$(Get-Date -Format s)  $(Split-Path -Leaf $PSCommandPath)`r`n$msg`r`n" } catch {}
    try { [System.Windows.Forms.MessageBox]::Show((T "Le lanceur a rencontré une erreur :`n`n$msg`n`n(détail dans mp_tools\launcher_error.txt)" "The launcher ran into an error:`n`n$msg`n`n(details in mp_tools\launcher_error.txt)"), 'Beasts & Bumpkins', 'OK', 'Error') | Out-Null } catch { Write-Host $msg }
    exit 1
}

$here     = Split-Path -Parent $MyInvocation.MyCommand.Definition
$gameDir  = Split-Path -Parent $here
$mapsDir  = Get-BBMapsDir $gameDir
$edDir    = Join-Path $here 'editeur'
$slotName = 'savegam9.sav'
$slotFile = Join-Path $gameDir $slotName
$backup   = Join-Path $mapsDir '_original_savegam9.sav'
$marker   = Join-Path $mapsDir '_carte_installee.txt'
$edIni    = Join-Path $gameDir 'mp_editeur.ini'
$mpIni    = Join-Path $gameDir 'mp_session.ini'
$enc1252  = [System.Text.Encoding]::GetEncoding(1252)

function Msg([string]$t, [string]$icon = 'Information') {
    [System.Windows.Forms.MessageBox]::Show($t, (T 'Éditeur d''origine' 'Original Editor'), 'OK', $icon) | Out-Null
}
function Restore-Slot {
    if (-not (Test-Path $marker)) { return }
    if (Test-Path $backup) { Copy-Item $backup $slotFile -Force; Remove-Item $backup -Force }
    elseif (Test-Path $slotFile) { Remove-Item $slotFile -Force }
    Remove-Item $marker -Force
}
function Map-Name([string]$path) {
    try {
        $b = [System.IO.File]::ReadAllBytes($path)
        if ($b.Length -lt 80) { return $null }
        if ([System.Text.Encoding]::ASCII.GetString($b, 0, 8) -notmatch '^MAPV1\.2\d$') { return $null }
        return $enc1252.GetString($b, 8, 64).Split([char]0)[0]
    } catch { return $null }
}
function File-Hash([string]$path) {
    if (-not (Test-Path $path)) { return '' }
    return (Get-FileHash -Algorithm MD5 -Path $path).Hash
}

if (-not (Test-Path (Join-Path $gameDir 'BEASTS.EXE'))) { Msg (T "BEASTS.EXE introuvable dans :`n$gameDir" "BEASTS.EXE not found in:`n$gameDir") 'Error'; exit 1 }
if (Get-Process BEASTS -ErrorAction SilentlyContinue) { Msg (T "Le jeu est déjà lancé. Fermez-le d'abord." "The game is already running. Close it first.") 'Warning'; exit 1 }
if (-not (Test-Path $mapsDir)) { New-Item -ItemType Directory $mapsDir | Out-Null }
Restore-Slot
if (Test-Path $mpIni) { Remove-Item $mpIni -Force }      # reste d'une partie réseau interrompue
if (Test-Path $edIni) { Remove-Item $edIni -Force }

# Module : le même dsound.dll que pour le multijoueur (installé s'il manque ou s'il est plus ancien)
$dllSrc = Join-Path $here 'dsound.dll'; $dllDst = Join-Path $gameDir 'dsound.dll'
if (Test-Path $dllSrc) {
    if (-not (Test-Path $dllDst) -or ((Get-Item $dllSrc).LastWriteTime -gt (Get-Item $dllDst).LastWriteTime)) { Copy-Item $dllSrc $dllDst -Force }
}
if (-not (Test-Path $dllDst)) { Msg (T "dsound.dll introuvable (ni dans le jeu, ni dans mp_tools)." "dsound.dll not found (neither in the game folder nor in mp_tools).") 'Error'; exit 1 }

# Cartes disponibles
$maps = @()
$vierge = Join-Path $edDir 'vierge.mis'
if (Test-Path $vierge) { $maps += [pscustomobject]@{ Nom = (T 'Nouvelle carte vierge (herbe)' 'New blank map (grass)'); Chemin = $vierge } }
foreach ($f in Get-ChildItem $mapsDir -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -match '^\.(mis|sav)$' -and $_.Name -notlike '_*' }) {
    $n = Map-Name $f.FullName
    if ($n -ne $null) { $maps += [pscustomobject]@{ Nom = "$n   ($($f.Name))"; Chemin = $f.FullName } }
}
$maps += [pscustomobject]@{ Nom = (T 'Aucune : menu du jeu (pour ouvrir une mission de la campagne)' 'None: game menu (to open a campaign mission)'); Chemin = '' }

$help = $(if ($script:BBEn) { @"
F11 : change mode  (game  ->  Edit Map  ->  Edit Script)
F9  : SAVE THE MAP  (file editeur_N.mis, picked up when the game closes)

PALETTE (in Edit Map, on the right of the screen) - the easiest way to place things
  P : next player (1 to 4, then neutral = creatures)
  Q / W : next / previous category
      Starting camp, Units, Animals, Buildings, Nature, Scenery, Items
  Wheel (or Page Up / Page Down) : choose in the list
  X or middle click : place on the tile under the mouse
  Y : hide / show the palette
  `"Starting camp`" places flag, campfire, crate and 6 villagers at once.
  Units are placed with their trade (peasant, archer, knight...).

OTHER EDIT MAP KEYS (tile under the mouse)
  Del : delete the object          Space : object info
  O then 3 digits : place an object by its number
      (list: mp_tools\editeur\Object-numbers.txt)
  Ins then 3 digits : choose a terrain tile
  / (keypad) : pick the tile under the mouse    * (keypad) : paint
  + / - (keypad) : brush size
  Home / End : corners of a rectangle     Tab : fill the rectangle
  Ctrl+L : recompute owners                F7 : coordinates

EDIT SCRIPT : mission scripts window (LOAD / SAVE MISSION).
Script victories and defeats are ignored in the editor.

When the game closes, this launcher offers to copy the map into the maps folder.
"@ } else { @"
F11 : changer de mode  (jeu  ->  Edit Map  ->  Edit Script)
F9  : ENREGISTRER LA CARTE  (fichier editeur_N.mis, repris à la fermeture)

PALETTE (en Edit Map, à droite de l'écran) - le plus simple pour poser
  P : joueur suivant (1 à 4, puis neutre = créatures)
  Q / W : catégorie suivante / précédente
      Camp de départ, Unités, Animaux, Bâtiments, Nature, Décor, Objets
  Molette (ou Page préc. / Page suiv.) : choisir dans la liste
  X ou clic du milieu : poser sur la case sous la souris
  Y : cacher / afficher la palette
  « Camp de départ » pose d'un coup drapeau, feu, caisse et 6 villageois.
  Les unités sont posées avec leur métier (paysan, archer, chevalier...).

AUTRES TOUCHES D'EDIT MAP (case sous la souris)
  Suppr : supprimer l'objet       Espace : infos sur l'objet
  O puis 3 chiffres : poser un objet par son numéro
      (liste : mp_tools\editeur\Numeros-des-objets.txt)
  Inser puis 3 chiffres : choisir une tuile de terrain
  / (pavé num.) : prendre la tuile visée    * (pavé num.) : peindre
  + / - (pavé num.) : taille du pinceau
  Origine / Fin : coins d'un rectangle     Tab : remplir le rectangle
  Ctrl+L : recalculer les propriétaires     F7 : coordonnées

EDIT SCRIPT : fenêtre des scripts de mission (LOAD / SAVE MISSION).
Les victoires et défaites des scripts sont ignorées dans l'éditeur.

À la fermeture du jeu, ce lanceur propose de copier la carte dans cartes\.
"@ })

$form = New-Object Windows.Forms.Form
$form.Text = (T 'Éditeur d''origine - Beasts & Bumpkins' 'Original Editor - Beasts & Bumpkins'); $form.Size = New-Object Drawing.Size(640, 640); $form.StartPosition = 'CenterScreen'
$form.Font = New-Object Drawing.Font('Segoe UI', 9.5); $form.FormBorderStyle = 'FixedDialog'; $form.MaximizeBox = $false
$lbl = New-Object Windows.Forms.Label; $lbl.Text = (T 'Carte à ouvrir dans l''éditeur :' 'Map to open in the editor:'); $lbl.SetBounds(12, 10, 600, 20)
$list = New-Object Windows.Forms.ListBox; $list.SetBounds(12, 32, 600, 150)
foreach ($m in $maps) { [void]$list.Items.Add($m.Nom) }
$list.SelectedIndex = 0
$txt = New-Object Windows.Forms.TextBox; $txt.Multiline = $true; $txt.ReadOnly = $true; $txt.ScrollBars = 'Vertical'
$txt.Font = New-Object Drawing.Font('Consolas', 9); $txt.Text = $help.Replace("`r`n", "`n").Replace("`n", "`r`n"); $txt.SetBounds(12, 192, 600, 350)
$ok = New-Object Windows.Forms.Button; $ok.Text = (T 'Lancer l''éditeur' 'Start the editor'); $ok.SetBounds(392, 552, 130, 32); $ok.DialogResult = 'OK'
$no = New-Object Windows.Forms.Button; $no.Text = (T 'Annuler' 'Cancel'); $no.SetBounds(530, 552, 82, 32); $no.DialogResult = 'Cancel'
$open = New-Object Windows.Forms.Button; $open.Text = (T 'Dossier cartes' 'Maps folder'); $open.SetBounds(12, 552, 120, 32)
$open.Add_Click({ Start-Process explorer.exe $mapsDir })
$null = Add-LangButton $form 142 555
$form.Controls.AddRange(@($lbl, $list, $txt, $ok, $no, $open)); $form.AcceptButton = $ok; $form.CancelButton = $no
$list.Add_DoubleClick({ $form.DialogResult = 'OK'; $form.Close() })
$dr = $form.ShowDialog(); if ($script:BBRestart) { Restart-BBLauncher }
if ($dr -ne 'OK' -or $list.SelectedIndex -lt 0) { exit 0 }
$map = $maps[$list.SelectedIndex]

# Installation de la carte dans l'emplacement 10 et réglage du module
$ini = @('editeur=1')
if ($map.Chemin) {
    if (Test-Path $slotFile) { Copy-Item $slotFile $backup -Force }
    Set-Content -Path $marker -Value (Split-Path -Leaf $map.Chemin) -Encoding UTF8
    Copy-Item $map.Chemin $slotFile -Force
    $ini += "slot=$slotName"
}
Set-Content -Path $edIni -Value (@($ini) + "lang=$env:BB_LANG") -Encoding ASCII
$hashes = @{}
for ($i = 0; $i -le 9; $i++) { $hashes[$i] = File-Hash (Join-Path $gameDir "savegam$i.sav") }
$start = Get-Date

try {
    $p = Start-Process -FilePath (Join-Path $gameDir 'BEASTS.EXE') -WorkingDirectory $gameDir -PassThru
    $p.WaitForExit()
} finally {
    if (Test-Path $edIni) { Remove-Item $edIni -Force }
}

# Cartes enregistrées pendant la session
$found = @()
$defName = if ($map.Chemin) { Map-Name $map.Chemin } else { 'carte' }
foreach ($f in Get-ChildItem $gameDir -File -Filter '*.mis' | Where-Object { ($_.Name -match '^editeur_\d+\.mis$') -or ($_.LastWriteTime -ge $start.AddSeconds(-2) -and $_.Name -match '^m\d+\.mis$') } | Sort-Object LastWriteTime) {
    $n = Map-Name $f.FullName; if ($n -eq $null) { continue }
    $how = if ($f.Name -like 'editeur_*') { 'F9' } else { 'SAVE MISSION' }
    $nm = if ($how -eq 'F9' -and $n) { $n } else { $defName }
    $found += [pscustomobject]@{ Src = $f.FullName; Desc = "$($f.Name) ($how, $($f.LastWriteTime.ToString('HH:mm:ss')))"; Nom = $nm; Temp = $false; T = $f.LastWriteTime }
}
for ($i = 0; $i -le 9; $i++) {
    $sf = Join-Path $gameDir "savegam$i.sav"
    if (-not (Test-Path $sf) -or (File-Hash $sf) -eq $hashes[$i]) { continue }
    $n = Map-Name $sf; if ($n -eq $null) { continue }
    $tmp = Join-Path $env:TEMP ('bb_editeur_{0}.mis' -f [guid]::NewGuid().ToString('N'))
    Copy-Item $sf $tmp -Force
    $found += [pscustomobject]@{ Src = $tmp; Desc = "sauvegarde, emplacement $($i + 1) ($((Get-Item $sf).LastWriteTime.ToString('HH:mm:ss')))"; Nom = $defName; Temp = $true; T = (Get-Item $sf).LastWriteTime }
}
Restore-Slot

if ($found.Count -eq 0) { exit 0 }
$found = @($found | Sort-Object T)

# Proposer de copier chaque carte dans cartes\
$f2 = New-Object Windows.Forms.Form
$h2 = 150 + 34 * $found.Count
$f2.Text = (T 'Cartes enregistrées' 'Saved maps'); $f2.Size = New-Object Drawing.Size(640, $h2); $f2.StartPosition = 'CenterScreen'
$f2.Font = New-Object Drawing.Font('Segoe UI', 9.5); $f2.FormBorderStyle = 'FixedDialog'; $f2.MaximizeBox = $false
$l2 = New-Object Windows.Forms.Label; $l2.Text = (T 'Copier dans le dossier cartes\ (nom du fichier à droite) :' 'Copy into the maps folder (file name on the right):'); $l2.SetBounds(12, 10, 600, 20)
$f2.Controls.Add($l2)
$rows = @(); $y = 38
foreach ($e in $found) {
    $c = New-Object Windows.Forms.CheckBox; $c.Text = $e.Desc; $c.Checked = ($e -eq $found[$found.Count - 1]); $c.SetBounds(12, $y, 380, 26)
    $safe = ($e.Nom -replace '[\\/:*?"<>|]', '_').Trim(); if (-not $safe) { $safe = 'carte' }
    $t = New-Object Windows.Forms.TextBox; $t.Text = "$safe.mis"; $t.SetBounds(400, $y, 212, 26)
    $f2.Controls.AddRange(@($c, $t)); $rows += , @($e, $c, $t); $y += 34
}
$b2 = New-Object Windows.Forms.Button; $b2.Text = (T 'Copier' 'Copy'); $b2.SetBounds(440, $y + 10, 85, 30); $b2.DialogResult = 'OK'
$n2 = New-Object Windows.Forms.Button; $n2.Text = (T 'Ignorer' 'Skip'); $n2.SetBounds(530, $y + 10, 82, 30); $n2.DialogResult = 'Cancel'
$f2.Controls.AddRange(@($b2, $n2)); $f2.AcceptButton = $b2; $f2.CancelButton = $n2
if ($f2.ShowDialog() -eq 'OK') {
    $done = @(); $copied = @{}
    foreach ($r in $rows) {
        if (-not $r[1].Checked) { continue }
        $name = $r[2].Text.Trim(); if (-not $name) { continue }
        if ($name -notmatch '\.(mis|sav)$') { $name += '.mis' }
        $dst = Join-Path $mapsDir $name
        if ((Test-Path $dst) -and ([System.Windows.Forms.MessageBox]::Show((T "$name existe déjà dans cartes\. Le remplacer ?" "$name already exists in the maps folder. Replace it?"), (T 'Éditeur d''origine' 'Original Editor'), 'YesNo', 'Question') -ne 'Yes')) { continue }
        # nom de la carte dans le fichier (64 octets après « MAPV1.2x ») = nom du fichier choisi
        $b = [System.IO.File]::ReadAllBytes($r[0].Src)
        $title = [System.IO.Path]::GetFileNameWithoutExtension($name); $tb = $enc1252.GetBytes($title)
        for ($k = 0; $k -lt 64; $k++) { $b[8 + $k] = if ($k -lt [Math]::Min($tb.Length, 63)) { $tb[$k] } else { 0 } }
        [System.IO.File]::WriteAllBytes($dst, $b); $done += $name; $copied[$r[0].Src] = 1
    }
    if ($done.Count) { Msg ((T "Copié dans cartes\ :`n" "Copied into the maps folder:`n") + ($done -join "`n") + (T "`n`nCes cartes sont jouables avec « Jouer une carte » et en multijoueur." "`n`nThese maps can be played with 'Play a Map' and in multiplayer.")) }
}
if (-not $copied) { $copied = @{} }
foreach ($e in $found) {
    if ($e.Temp -and (Test-Path $e.Src)) { Remove-Item $e.Src -Force }
    elseif ($copied.ContainsKey($e.Src) -and $e.Src -like '*editeur_*.mis' -and (Test-Path $e.Src)) { Remove-Item $e.Src -Force }   # F9 copié dans cartes\ : plus besoin
}
