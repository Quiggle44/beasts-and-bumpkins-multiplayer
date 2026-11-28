# Beasts & Bumpkins - extraire les modèles d'objets pour l'éditeur de cartes (à faire une seule fois).
#
# Le jeu est lancé avec le module dsound.dll en mode « extraction » : dès qu'une partie est chargée
# (n'importe quelle mission ou sauvegarde), il crée un exemplaire de chaque type d'objet absent
# des missions de la campagne et les enregistre dans  <jeu>\modeles_objets.bin.
# Rien n'est sauvegardé dans la partie, MISSIONS.BOX et BEASTS.EXE ne sont pas modifiés.

. (Join-Path $PSScriptRoot 'launcher_base.ps1')   # language (T 'français' 'English') and maps folder
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
trap {
    $msg = "$($_.Exception.Message)`r`nLigne $($_.InvocationInfo.ScriptLineNumber) : $($_.InvocationInfo.Line.Trim())"
    try { Add-Content -Path (Join-Path $PSScriptRoot 'launcher_error.txt') -Value "$(Get-Date -Format s)  $(Split-Path -Leaf $PSCommandPath)`r`n$msg`r`n" } catch {}
    try { [System.Windows.Forms.MessageBox]::Show((T "Le lanceur a rencontré une erreur :`n`n$msg" "The launcher ran into an error:`n`n$msg"), 'Beasts & Bumpkins', 'OK', 'Error') | Out-Null } catch { Write-Host $msg }
    exit 1
}
function Msg([string]$t, [string]$icon = 'Information') { [System.Windows.Forms.MessageBox]::Show($t, (T 'Extraire les objets' 'Extract Objects'), 'OK', $icon) | Out-Null }

$here    = Split-Path -Parent $MyInvocation.MyCommand.Definition
$gameDir = Split-Path -Parent $here
$session = Join-Path $gameDir 'mp_session.ini'
$out     = Join-Path $gameDir 'modeles_objets.bin'
if (-not (Test-Path (Join-Path $gameDir 'BEASTS.EXE'))) { Msg (T "BEASTS.EXE introuvable dans :`n$gameDir" "BEASTS.EXE not found in:`n$gameDir") 'Error'; exit 1 }
if (Get-Process BEASTS -ErrorAction SilentlyContinue) { Msg (T "Le jeu est déjà lancé. Fermez-le d'abord." "The game is already running. Close it first.") 'Warning'; exit 1 }

$dllSrc = Join-Path $here 'dsound.dll'; $dllDst = Join-Path $gameDir 'dsound.dll'
if (-not (Test-Path $dllSrc)) { Msg (T "dsound.dll manque dans le dossier mp_tools." "dsound.dll is missing from the mp_tools folder.") 'Error'; exit 1 }
if (-not (Test-Path $dllDst) -or (Get-FileHash $dllSrc).Hash -ne (Get-FileHash $dllDst).Hash) { Copy-Item $dllSrc $dllDst -Force }

Set-Content -Path $session -Value @("dump=1", "lang=$env:BB_LANG") -Encoding ASCII
Msg ((T "Le jeu va se lancer.`n`n1. Chargez n'importe quelle mission ou sauvegarde (de préférence une grande carte).`n" "The game will start.`n`n1. Load any mission or saved game (preferably a large map).`n") +
     (T "2. Attendez le message « Extraction terminée » en haut de l'écran (2 à 3 secondes).`n" "2. Wait for the message 'Extraction terminee' / 'Extraction done' at the top of the screen (2 to 3 seconds).`n") +
     (T "3. Quittez le jeu SANS sauvegarder.`n`nDes objets apparaissent près de votre village : c'est normal." "3. Quit the game WITHOUT saving.`n`nObjects appear near your village: this is normal."))
try {
    $p = Start-Process -FilePath (Join-Path $gameDir 'BEASTS.EXE') -WorkingDirectory $gameDir -PassThru
    $p.WaitForExit()
} finally {
    if (Test-Path $session) { Remove-Item $session -Force }
}
if (Test-Path $out) { Msg (T "Extraction réussie :`n$out`n`nCe fichier contient les modèles d'objets utilisés par l'Atelier de cartes." "Extraction succeeded:`n$out`n`nThis file holds the object templates used by the Map Workshop.") }
else { Msg (T "Le fichier modeles_objets.bin n'a pas été créé. Voir mp_log.txt dans le dossier du jeu." "The file modeles_objets.bin was not created. See mp_log.txt in the game folder.") 'Warning' }
