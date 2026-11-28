# Beasts & Bumpkins - lancer une carte personnalisée sans toucher aux missions de la campagne.
#
# Principe : le jeu sait charger une mission complète depuis une sauvegarde (savegamN.sav),
# qui a exactement le format .MIS. Ce script :
#   1. liste les cartes du dossier  <jeu>\cartes\*.MIS
#   2. met de côté la sauvegarde de l'emplacement choisi (par défaut le 10 = savegam9.sav)
#   3. y copie la carte, lance le jeu, puis
#   4. remet la sauvegarde d'origine quand le jeu se ferme.
# MISSIONS.BOX et BEASTS.EXE ne sont jamais modifiés.
#
# Utilisation : double-cliquez « Jouer-une-carte.bat » (dans le dossier mp_tools).

. (Join-Path $PSScriptRoot 'launcher_base.ps1')   # language (T 'français' 'English') and maps folder
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

# Toute erreur est affichée et notée dans mp_tools\launcher_error.txt (au lieu de fermer la fenêtre sans rien dire).
trap {
    $msg = "$($_.Exception.Message)`r`nLigne $($_.InvocationInfo.ScriptLineNumber) : $($_.InvocationInfo.Line.Trim())"
    try { Add-Content -Path (Join-Path $PSScriptRoot 'launcher_error.txt') -Value "$(Get-Date -Format s)  $(Split-Path -Leaf $PSCommandPath)`r`n$msg`r`n" } catch {}
    try { [System.Windows.Forms.MessageBox]::Show((T "Le lanceur a rencontré une erreur :`n`n$msg`n`n(détail dans mp_tools\launcher_error.txt)" "The launcher ran into an error:`n`n$msg`n`n(details in mp_tools\launcher_error.txt)"), 'Beasts & Bumpkins', 'OK', 'Error') | Out-Null } catch { Write-Host $msg }
    exit 1
}

$here    = Split-Path -Parent $MyInvocation.MyCommand.Definition
$gameDir = Split-Path -Parent $here                       # mp_tools est dans le dossier du jeu
$mapsDir = Get-BBMapsDir $gameDir
$slot    = 9                                              # savegam9.sav = « emplacement 10 » dans le jeu
$slotFile   = Join-Path $gameDir ("savegam{0}.sav" -f $slot)
$backupFile = Join-Path $mapsDir ("_original_savegam{0}.sav" -f $slot)
$marker     = Join-Path $mapsDir '_carte_installee.txt'

function Msg([string]$t, [string]$icon = 'Information') {
    [System.Windows.Forms.MessageBox]::Show($t, (T 'Jouer une carte' 'Play a Map'), 'OK', $icon) | Out-Null
}

# Remet la sauvegarde d'origine (après la partie, ou si une session précédente a été interrompue)
function Restore-Slot {
    if (-not (Test-Path $marker)) { return }
    if (Test-Path $backupFile) { Copy-Item $backupFile $slotFile -Force; Remove-Item $backupFile -Force }
    elseif (Test-Path $slotFile) { Remove-Item $slotFile -Force }   # l'emplacement était vide avant
    Remove-Item $marker -Force
}

if (-not (Test-Path (Join-Path $gameDir 'BEASTS.EXE'))) { Msg (T "BEASTS.EXE introuvable dans :`n$gameDir" "BEASTS.EXE not found in:`n$gameDir") 'Error'; exit 1 }
if (-not (Test-Path $mapsDir)) { New-Item -ItemType Directory $mapsDir | Out-Null }
if (Get-Process BEASTS -ErrorAction SilentlyContinue) { Msg (T "Le jeu est déjà lancé. Fermez-le d'abord." "The game is already running. Close it first.") 'Warning'; exit 1 }
Restore-Slot

# Cartes du dossier, la plus récente d'abord, avec leur fiche et leur aperçu (cartes_commun.ps1)
. (Join-Path $here 'maps_common.ps1')
$maps = Get-CartesListe $mapsDir
if ($maps.Count -eq 0) {
    Msg ((T "Aucune carte trouvée.`n`nCréez une carte avec l'Atelier de cartes, puis « Enregistrer dans le dossier cartes du jeu » " "No map found.`n`nCreate a map with the Map Workshop, then use 'Save into the game's maps folder' ") +
         (T "(ou placez le .MIS téléchargé dans :`n$mapsDir)" "(or put the downloaded .MIS in:`n$mapsDir)")) 'Warning'
    Start-Process explorer.exe $mapsDir; exit 0
}

# Fenêtre de choix
$form = New-Object Windows.Forms.Form
$form.Text = (T 'Jouer une carte - Beasts & Bumpkins' 'Play a Map - Beasts & Bumpkins'); $form.Size = New-Object Drawing.Size(780, 480); $form.StartPosition = 'CenterScreen'
$form.Font = New-Object Drawing.Font('Segoe UI', 10)
$lbl = New-Object Windows.Forms.Label
$lbl.Text = (T "Choisissez une carte. Dans le jeu : « Charger une partie », emplacement 10." "Choose a map. In the game: 'Load game', slot 10.")
$lbl.SetBounds(12, 10, 480, 40)
$list = New-Object Windows.Forms.ListBox
$list.SetBounds(12, 52, 480, 260)
foreach ($m in $maps) { [void]$list.Items.Add(((T "{0}   ({1}, {2} village{3})" "{0}   ({1}, {2} village{3})") -f $m.Nom, $m.Fichier, $m.Villages, $(if ($m.Villages -gt 1) { 's' }))) }
$ap = New-ApercuCarte $form 506 10 150
$list.Add_SelectedIndexChanged({ if ($list.SelectedIndex -ge 0) { Show-ApercuCarte $ap $maps[$list.SelectedIndex] } })
$list.SelectedIndex = 0   # la plus récente
$ok = New-Object Windows.Forms.Button; $ok.Text = (T 'Jouer' 'Play'); $ok.SetBounds(312, 325, 85, 32); $ok.DialogResult = 'OK'
$no = New-Object Windows.Forms.Button; $no.Text = (T 'Annuler' 'Cancel'); $no.SetBounds(407, 325, 85, 32); $no.DialogResult = 'Cancel'
$open = New-Object Windows.Forms.Button; $open.Text = (T 'Ouvrir le dossier cartes' 'Open the maps folder'); $open.SetBounds(12, 325, 190, 32)
$open.Add_Click({ Start-Process explorer.exe $mapsDir })
$null = Add-LangButton $form 12 370
$form.Controls.AddRange(@($lbl, $list, $ok, $no, $open)); $form.AcceptButton = $ok; $form.CancelButton = $no
$list.Add_DoubleClick({ $form.DialogResult = 'OK'; $form.Close() })
$dr = $form.ShowDialog(); if ($script:BBRestart) { Restart-BBLauncher }
if ($dr -ne 'OK' -or $list.SelectedIndex -lt 0) { exit 0 }
$map = $maps[$list.SelectedIndex]

# Installer la carte dans l'emplacement 10 en gardant la sauvegarde d'origine
if (Test-Path $slotFile) { Copy-Item $slotFile $backupFile -Force }
Set-Content -Path $marker -Value $map.Fichier -Encoding UTF8
Copy-Item $map.Chemin $slotFile -Force

Msg ((T "Carte installée : « $($map.Nom) ».`n`nDans le jeu, choisissez « Charger une partie » puis l'emplacement 10.`n" "Map installed: '$($map.Nom)'.`n`nIn the game, choose 'Load game', then slot 10.`n") +
     (T "Ne sauvegardez pas dans l'emplacement 10 pendant la partie : il sera restauré à la fermeture du jeu." "Do not save into slot 10 during the game: it is restored when the game closes."))

try {
    $p = Start-Process -FilePath (Join-Path $gameDir 'BEASTS.EXE') -WorkingDirectory $gameDir -PassThru
    $p.WaitForExit()
} finally {
    Restore-Slot
}
