# Beasts & Bumpkins - lancer une partie multijoueur (héberger ou rejoindre).
#
# - Installe le module réseau (dsound.dll) dans le dossier du jeu s'il manque. Sans partie
#   multijoueur en cours, ce module ne fait rien : le jeu solo est inchangé.
# - Hôte  : choisit la carte (dossier cartes\), le mode et le nombre de joueurs, puis lance le jeu.
# - Invité : saisit l'adresse de l'hôte ; la carte est récupérée automatiquement chez l'hôte.
# - Dans tous les cas, la carte est installée dans l'emplacement de sauvegarde 10 (savegam9.sav),
#   la sauvegarde d'origine est remise à la fermeture du jeu. Les missions ne sont jamais modifiées.
#
# Utilisation : double-cliquez « Partie-multijoueur.bat » (dossier mp_tools).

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
Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Net.Sockets;
public class BBNet {
    static uint[] T;
    public static uint Crc32(byte[] b) {
        if (T == null) { T = new uint[256]; for (uint n = 0; n < 256; n++) { uint c = n; for (int k = 0; k < 8; k++) c = ((c & 1) != 0) ? 0xEDB88320u ^ (c >> 1) : c >> 1; T[n] = c; } }
        uint r = 0xFFFFFFFFu; foreach (byte x in b) r = T[(r ^ x) & 0xFF] ^ (r >> 8); return ~r;
    }
    public string MapName; public int Seats; public int Mode; public byte[] Map;
    // Décompression des blocs de la carte (0 n = n octets nuls).
    static byte[] Rle(byte[] b, int o, int len, int n) {
        byte[] d = new byte[n]; int i = o, k = 0, end = o + len;
        while (k < n && i < end) { byte x = b[i++]; if (x != 0) d[k++] = x; else { int z = b[i++]; k += z; } }
        return d;
    }
    // Villages de la carte : nombre de drapeaux de propriété (type 98) par joueur 0..4 ; null si illisible.
    public static int[] Villages(byte[] b) {
        try {
            int o = 8 + 64; int h = b[o + 1]; o += 2;
            for (int y = 0; y < h; y++) o += 4 + (int)BitConverter.ToUInt32(b, o);
            o += 8; int n = (int)BitConverter.ToUInt32(b, o); o += 4;
            int[] v = new int[5];
            for (int i = 0; i < n; i++) {
                if (b[o++] == 0) continue;
                int L = (int)BitConverter.ToUInt32(b, o); o += 4;
                byte[] d = Rle(b, o, L, 0x13A); o += L;
                if (BitConverter.ToUInt32(d, 0xEC) != 0) o += d[0xF0];
                if (d[0xD4] == 0x62) o += 0x20;
                if (BitConverter.ToUInt32(d, 0x38) != 0) o += 2;
                if (d[0xD4] == 98 && d[0xF7] < 5) v[d[0xF7]]++;
            }
            return v;
        } catch { return null; }
    }
    static byte[] ReadExact(Stream s, int n) { byte[] b = new byte[n]; int o = 0; while (o < n) { int r = s.Read(b, o, n - o); if (r <= 0) throw new IOException((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "Connection closed by the host" : "Connexion fermée par l'hôte")); o += r; } return b; }
    // Demande la carte à l'hôte (le jeu de l'hôte doit être lancé).
    public static BBNet FetchMap(string host, int port, string name) {
        using (TcpClient c = new TcpClient()) {
            IAsyncResult ar = c.BeginConnect(host, port, null, null);
            if (!ar.AsyncWaitHandle.WaitOne(5000)) throw new IOException((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "The host does not answer (" : "L'hôte ne répond pas (") + host + ":" + port + ")");
            c.EndConnect(ar);
            NetworkStream s = c.GetStream(); s.ReadTimeout = 15000;
            byte[] p = new byte[43];
            BitConverter.GetBytes(0x504D4242u).CopyTo(p, 0); BitConverter.GetBytes((ushort)31).CopyTo(p, 4); p[6] = 0;
            byte[] nm = System.Text.Encoding.ASCII.GetBytes(name); Array.Copy(nm, 0, p, 7, Math.Min(nm.Length, 31));
            byte[] f = new byte[5 + p.Length]; BitConverter.GetBytes((uint)(p.Length + 1)).CopyTo(f, 0); f[4] = 1; p.CopyTo(f, 5);
            s.Write(f, 0, f.Length);
            BBNet r = new BBNet();
            for (int i = 0; i < 2; i++) {
                byte[] h = ReadExact(s, 5); int len = (int)BitConverter.ToUInt32(h, 0) - 1; byte type = h[4];
                if (len < 0 || len > 16 * 1024 * 1024) throw new IOException((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "Invalid answer from the host" : "Réponse invalide de l'hôte"));
                byte[] d = ReadExact(s, len);
                if (type == 8) throw new IOException((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "Refused by the host: " : "Refusé par l'hôte : ") + System.Text.Encoding.ASCII.GetString(d));
                if (type == 2) { r.Seats = d[1]; r.Mode = d[7]; r.MapName = System.Text.Encoding.GetEncoding(1252).GetString(d, 16, 64).Split('\0')[0]; }
                else if (type == 3) r.Map = d;
            }
            if (r.Map == null) throw new IOException((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "The host did not send a map" : "L'hôte n'a pas envoyé de carte"));
            return r;
        }
    }
}
'@

$here     = Split-Path -Parent $MyInvocation.MyCommand.Definition
$gameDir  = Split-Path -Parent $here
$mapsDir  = Get-BBMapsDir $gameDir
$exe      = Join-Path $gameDir 'BEASTS.EXE'
$session  = Join-Path $gameDir 'mp_session.ini'
$slotFile = Join-Path $gameDir 'savegam9.sav'
$backup   = Join-Path $mapsDir '_original_savegam9.sav'
$marker   = Join-Path $mapsDir '_carte_installee.txt'
$cfgFile  = Join-Path $here 'multiplayer.cfg'
$port     = 47621

function Msg([string]$t, [string]$icon = 'Information') { [System.Windows.Forms.MessageBox]::Show($t, (T 'Partie multijoueur' 'Multiplayer Game'), 'OK', $icon) | Out-Null }
function Restore-Slot {
    if (-not (Test-Path $marker)) { return }
    if (Test-Path $backup) { Copy-Item $backup $slotFile -Force; Remove-Item $backup -Force } elseif (Test-Path $slotFile) { Remove-Item $slotFile -Force }
    Remove-Item $marker -Force
}
function Install-Slot([string]$path, [string]$label) {
    if (Test-Path $slotFile) { Copy-Item $slotFile $backup -Force }
    Set-Content -Path $marker -Value $label -Encoding UTF8
    Copy-Item $path $slotFile -Force
}

if (-not (Test-Path $exe)) { Msg (T "BEASTS.EXE introuvable dans :`n$gameDir" "BEASTS.EXE not found in:`n$gameDir") 'Error'; exit 1 }
if (Get-Process BEASTS -ErrorAction SilentlyContinue) { Msg (T "Le jeu est déjà lancé. Fermez-le d'abord." "The game is already running. Close it first.") 'Warning'; exit 1 }
if (-not (Test-Path $mapsDir)) { New-Item -ItemType Directory $mapsDir | Out-Null }
Restore-Slot
if (Test-Path $session) { Remove-Item $session -Force }

# module réseau
$dllSrc = Join-Path $here 'dsound.dll'; $dllDst = Join-Path $gameDir 'dsound.dll'
if (-not (Test-Path $dllSrc)) { Msg (T "dsound.dll manque dans le dossier mp_tools." "dsound.dll is missing from the mp_tools folder.") 'Error'; exit 1 }
if (-not (Test-Path $dllDst) -or (Get-FileHash $dllSrc).Hash -ne (Get-FileHash $dllDst).Hash) { Copy-Item $dllSrc $dllDst -Force }

# réglages mémorisés
$saved = @{ name = $env:USERNAME; host = ''; mode = 'versus'; seats = '2'; map = ''; delay = '4'; disease = 'carte'; gold = 'carte'; tech = 'carte'; fow = '1'; villages = 'h,h,o,o'; teams = '0,1,0,1'; ai = '2' }
if (Test-Path $cfgFile) { foreach ($l in Get-Content $cfgFile) { if ($l -match '^([^=]+)=(.*)$') { $saved[$matches[1]] = $matches[2] } } }

# cartes disponibles : la plus récente d'abord, avec leur fiche (cartes_commun.ps1)
. (Join-Path $here 'maps_common.ps1')
$maps = Get-CartesListe $mapsDir
$defMap = Select-CarteDefaut $maps $saved.map $cfgFile

# ---------------------------------------------------------------- fenêtre
$form = New-Object Windows.Forms.Form
$form.Text = (T 'Partie multijoueur - Beasts & Bumpkins' 'Multiplayer Game - Beasts & Bumpkins'); $form.ClientSize = New-Object Drawing.Size(816, 694)
$null = Add-LangButton $form 712 10
$form.StartPosition = 'CenterScreen'; $form.Font = New-Object Drawing.Font('Segoe UI', 10); $form.FormBorderStyle = 'FixedDialog'; $form.MaximizeBox = $false
function Add-FormLabel($t, $x, $y, $w = 160) { $l = New-Object Windows.Forms.Label; $l.Text = $t; $l.SetBounds($x, $y + 3, $w, 24); $form.Controls.Add($l); $l }

Add-FormLabel (T 'Votre nom' 'Your name') 16 14 | Out-Null
$tName = New-Object Windows.Forms.TextBox; $tName.SetBounds(180, 14, 200, 26); $tName.MaxLength = 31; $tName.Text = $saved.name; $form.Controls.Add($tName)

$rHost = New-Object Windows.Forms.RadioButton; $rHost.Text = (T 'Héberger la partie' 'Host the game'); $rHost.SetBounds(16, 54, 250, 26); $rHost.Checked = $true; $form.Controls.Add($rHost)
$rJoin = New-Object Windows.Forms.RadioButton; $rJoin.Text = (T 'Rejoindre une partie' 'Join a game'); $rJoin.SetBounds(280, 54, 250, 26); $form.Controls.Add($rJoin)

$gHost = New-Object Windows.Forms.GroupBox; $gHost.Text = (T 'Hôte' 'Host'); $gHost.SetBounds(16, 88, 528, 470); $form.Controls.Add($gHost)
function Add-GroupLabel($t, $x, $y) { $l = New-Object Windows.Forms.Label; $l.Text = $t; $l.SetBounds($x, $y + 3, 150, 24); $gHost.Controls.Add($l) }
Add-GroupLabel (T 'Carte' 'Map') 12 28
$cMap = New-Object Windows.Forms.ComboBox; $cMap.DropDownStyle = 'DropDownList'; $cMap.SetBounds(164, 28, 350, 26); $gHost.Controls.Add($cMap)
foreach ($m in $maps) { [void]$cMap.Items.Add((Format-CarteItem $m)) }
# aperçu de la carte choisie (terrain, routes, villages numérotés) et sa fiche
$apT = Add-FormLabel (T 'Aperçu de la carte' 'Map preview') 558 66 240
$ap = New-ApercuCarte $form 558 96 280   # le texte s'arrête au-dessus des boutons Lancer / Annuler
$cMap.Add_SelectedIndexChanged({ if ($cMap.SelectedIndex -ge 0) { Show-ApercuCarte $ap $maps[$cMap.SelectedIndex] } })
if ($maps.Count -gt 0) { $cMap.SelectedIndex = $defMap }
Add-GroupLabel 'Mode' 12 62
$cMode = New-Object Windows.Forms.ComboBox; $cMode.DropDownStyle = 'DropDownList'; $cMode.SetBounds(164, 62, 350, 26); $gHost.Controls.Add($cMode)
[void]$cMode.Items.Add((T 'Versus : chacun pour soi' 'Versus: every player for themselves'))
[void]$cMode.Items.Add((T 'Coop : tous les humains alliés contre l''ordinateur' 'Coop: all humans allied against the computer'))
[void]$cMode.Items.Add((T 'Équipes : alliances choisies ci-dessous' 'Teams: alliances chosen below'))
$cMode.SelectedIndex = $(switch ($saved.mode) { 'coop' { 1 } 'equipes' { 2 } default { 0 } })

# tableau des villages de la carte (joueurs 1 à 4) : occupant et équipe
$hdr1 = New-Object Windows.Forms.Label; $hdr1.Text = (T 'Occupant' 'Occupant'); $hdr1.SetBounds(164, 96, 180, 20); $hdr1.ForeColor = [System.Drawing.Color]::DimGray; $gHost.Controls.Add($hdr1)
$hdr2 = New-Object Windows.Forms.Label; $hdr2.Text = (T 'Équipe' 'Team'); $hdr2.SetBounds(354, 96, 120, 20); $hdr2.ForeColor = [System.Drawing.Color]::DimGray; $gHost.Controls.Add($hdr2)
$occVals = @('h', 'o', 'a'); $savedOcc = @($saved.villages -split ','); $savedTeam = @($saved.teams -split ',')
$rowsV = @()
for ($i = 0; $i -lt 4; $i++) {
    $y = 118 + 30 * $i
    $l = New-Object Windows.Forms.Label; $l.SetBounds(12, $y + 3, 150, 24); $gHost.Controls.Add($l)
    $co = New-Object Windows.Forms.ComboBox; $co.DropDownStyle = 'DropDownList'; $co.SetBounds(164, $y, 180, 26); $gHost.Controls.Add($co)
    [void]$co.Items.Add((T 'Joueur humain' 'Human player')); [void]$co.Items.Add((T 'Ordinateur' 'Computer')); [void]$co.Items.Add((T 'Absent (retiré)' 'Absent (removed)'))
    $iv = [array]::IndexOf($occVals, $(if ($i -lt $savedOcc.Count) { $savedOcc[$i].Trim() } else { 'o' })); $co.SelectedIndex = [Math]::Max(0, $iv)
    $ct = New-Object Windows.Forms.ComboBox; $ct.DropDownStyle = 'DropDownList'; $ct.SetBounds(354, $y, 110, 26); $gHost.Controls.Add($ct)
    foreach ($t in 1..4) { [void]$ct.Items.Add((T "Équipe $t" "Team $t")) }
    $it = 0; if ($i -lt $savedTeam.Count) { [int]::TryParse($savedTeam[$i], [ref]$it) | Out-Null }; $ct.SelectedIndex = [Math]::Min(3, [Math]::Max(0, $it))
    $rowsV += , @($l, $co, $ct)
}
Add-GroupLabel (T 'Ordinateur' 'Computer') 12 240
$cAI = New-Object Windows.Forms.ComboBox; $cAI.DropDownStyle = 'DropDownList'; $cAI.SetBounds(164, 240, 300, 26); $gHost.Controls.Add($cAI)
[void]$cAI.Items.Add((T 'Passif : se défend seulement' 'Passive: only defends itself')); [void]$cAI.Items.Add((T 'Facile' 'Easy')); [void]$cAI.Items.Add('Normal'); [void]$cAI.Items.Add((T 'Difficile' 'Hard'))
$iai = 2; [int]::TryParse($saved.ai, [ref]$iai) | Out-Null; $cAI.SelectedIndex = [Math]::Min(3, [Math]::Max(0, $iai))
$updRows = {
    $nv = 4; if ($maps.Count -gt 0 -and $cMap.SelectedIndex -ge 0) { $nv = $maps[$cMap.SelectedIndex].Villages }
    for ($i = 0; $i -lt 4; $i++) {
        $r = $rowsV[$i]; $vis = $i -lt $nv
        $r[0].Text = $(if ($i -eq 0) { (T "Village 1 (vous)" "Village 1 (you)") } else { (T "Village $($i + 1)" "Village $($i + 1)") })
        foreach ($c in $r) { $c.Visible = $vis }
        $r[2].Enabled = ($cMode.SelectedIndex -eq 2)
    }
    if ($rowsV[0][1].SelectedIndex -ne 0) { $rowsV[0][1].SelectedIndex = 0 }   # l'hôte joue le premier village
    $hdr2.Enabled = ($cMode.SelectedIndex -eq 2)
}
# carte générée en équipes : la fiche donne l'équipe de chaque village -> mode Équipes et alliances réglés d'office (modifiables)
$applyTeams = {
    if ($cMap.SelectedIndex -lt 0) { return }
    $fi = $maps[$cMap.SelectedIndex].Fiche
    if ($fi -and $fi.equipes) {
        $eq = @($fi.equipes); $cMode.SelectedIndex = 2
        for ($i = 0; $i -lt [Math]::Min(4, $eq.Count); $i++) { $rowsV[$i][2].SelectedIndex = [Math]::Min(3, [int]$eq[$i]) }
    }
}
$cMap.Add_SelectedIndexChanged($applyTeams)
if ($maps.Count -gt 0 -and $maps[$defMap].Fichier -ne $saved.map) { & $applyTeams }   # nouvelle carte proposée
$cMap.Add_SelectedIndexChanged($updRows); $cMode.Add_SelectedIndexChanged($updRows); $rowsV[0][1].Add_SelectedIndexChanged($updRows)

Add-GroupLabel (T 'Délai réseau (tours)' 'Network delay (turns)') 12 276
$nDelay = New-Object Windows.Forms.NumericUpDown; $nDelay.Minimum = 2; $nDelay.Maximum = 16; $nDelay.Value = [int]$saved.delay; $nDelay.SetBounds(164, 276, 60, 26); $gHost.Controls.Add($nDelay)
$hint = New-Object Windows.Forms.Label; $hint.SetBounds(232, 276, 290, 26); $hint.Text = (T '4 = réseau local ; 8 à 12 par Internet' '4 = local network; 8 to 12 over the Internet'); $hint.ForeColor = [System.Drawing.Color]::DimGray; $gHost.Controls.Add($hint)
$ips = ([System.Net.Dns]::GetHostAddresses([System.Net.Dns]::GetHostName()) | Where-Object { $_.AddressFamily -eq 'InterNetwork' } | ForEach-Object { $_.ToString() }) -join '   '
Add-GroupLabel (T 'Maladies' 'Diseases') 12 312
$cDis = New-Object Windows.Forms.ComboBox; $cDis.DropDownStyle = 'DropDownList'; $cDis.SetBounds(164, 312, 200, 26); $gHost.Controls.Add($cDis)
$disVals = @('carte', '0', '5', '10', '20', '30', '50', '80', '100')
foreach ($d in $disVals) { [void]$cDis.Items.Add($(if ($d -eq 'carte') { (T 'Comme la carte' 'As in the map') } elseif ($d -eq '0') { (T 'Aucune (0 %)' 'None (0 %)') } else { "$d %" })) }
$cDis.SelectedIndex = [Math]::Max(0, [array]::IndexOf($disVals, [string]$saved.disease))
$dhint = New-Object Windows.Forms.Label; $dhint.SetBounds(372, 312, 150, 26); $dhint.Text = 'grippe, lurgitite, peste'; $dhint.ForeColor = [System.Drawing.Color]::DimGray; $gHost.Controls.Add($dhint)
Add-GroupLabel (T 'Or de départ' 'Starting gold') 12 346
$cGold = New-Object Windows.Forms.ComboBox; $cGold.DropDownStyle = 'DropDownList'; $cGold.SetBounds(164, 346, 150, 26); $gHost.Controls.Add($cGold)
$goldVals = @('carte', '1000', '2000', '4000', '8000', '15000', '30000')
foreach ($g in $goldVals) { [void]$cGold.Items.Add($(if ($g -eq 'carte') { (T 'Comme la carte' 'As in the map') } else { (T "$g pièces" "$g gold") })) }
$cGold.SelectedIndex = [Math]::Max(0, [array]::IndexOf($goldVals, [string]$saved.gold))
$lTech = New-Object Windows.Forms.Label; $lTech.Text = (T 'Technologie' 'Technology'); $lTech.SetBounds(324, 349, 86, 24); $gHost.Controls.Add($lTech)
$cTech = New-Object Windows.Forms.ComboBox; $cTech.DropDownStyle = 'DropDownList'; $cTech.SetBounds(410, 346, 104, 26); $gHost.Controls.Add($cTech)
$techVals = @('carte', '1', '2', '3', '4', '5')
foreach ($t in $techVals) { [void]$cTech.Items.Add($(if ($t -eq 'carte') { (T 'Comme la carte' 'As in the map') } elseif ($t -eq '1') { '1 (base)' } elseif ($t -eq '5') { '5 (tout)' } else { $t })) }
$cTech.SelectedIndex = [Math]::Max(0, [array]::IndexOf($techVals, [string]$saved.tech))
$tt = New-Object Windows.Forms.ToolTip
$tt.SetToolTip($cGold, (T "Or de chaque village au début de la partie (humains et ordinateur)." "Gold of each village at the start of the game (humans and computer)."))
$tt.SetToolTip($cTech, (T "Bâtiments proposés au menu de construction : 1 = bâtiments de base, 3 = + guilde des fantassins, 4 = + archers, chevaliers, poste de guet, 5 = tous (prison, écuries…)." "Buildings offered in the build menu: 1 = basic buildings, 3 = + footmen guild, 4 = + archers, knights, lookout post, 5 = all (prison, stables…)."))
$chkFow = New-Object Windows.Forms.CheckBox; $chkFow.Text = (T 'Brouillard de guerre : assombrir les zones que vos unités ne surveillent plus' 'Fog of war: darken the areas your units no longer watch'); $chkFow.SetBounds(12, 380, 504, 26); $chkFow.Checked = ($saved.fow -ne '0'); $gHost.Controls.Add($chkFow)
$ipl = New-Object Windows.Forms.Label; $ipl.SetBounds(12, 414, 504, 50)
$ipl.Text = (T "Adresse à donner aux autres joueurs : $ips`n(port $port ; par Internet, ouvrez ce port TCP sur votre box)" "Address to give to the other players: $ips`n(port $port; over the Internet, open this TCP port on your router)"); $gHost.Controls.Add($ipl)
& $updRows

$gJoin = New-Object Windows.Forms.GroupBox; $gJoin.Text = (T 'Invité' 'Guest'); $gJoin.SetBounds(16, 566, 528, 64); $form.Controls.Add($gJoin)
$lj = New-Object Windows.Forms.Label; $lj.Text = (T "Adresse de l'hôte" "Host address"); $lj.SetBounds(12, 27, 150, 24); $gJoin.Controls.Add($lj)
$tHost = New-Object Windows.Forms.TextBox; $tHost.SetBounds(164, 24, 350, 26); $tHost.Text = $saved.host; $gJoin.Controls.Add($tHost)

$bGo = New-Object Windows.Forms.Button; $bGo.Text = (T 'Lancer' 'Start'); $bGo.SetBounds(616, 646, 90, 34); $form.Controls.Add($bGo); $form.AcceptButton = $bGo
$bNo = New-Object Windows.Forms.Button; $bNo.Text = (T 'Annuler' 'Cancel'); $bNo.SetBounds(710, 646, 90, 34); $bNo.DialogResult = 'Cancel'; $form.Controls.Add($bNo); $form.CancelButton = $bNo
$bGo.BringToFront(); $bNo.BringToFront()
$upd = { $gHost.Enabled = $rHost.Checked; $gJoin.Enabled = $rJoin.Checked; $ap.Image.Visible = $rHost.Checked; $ap.Texte.Visible = $rHost.Checked; $apT.Visible = $rHost.Checked }
$rHost.Add_CheckedChanged($upd); $rJoin.Add_CheckedChanged($upd); & $upd
if ($saved.host -and $maps.Count -eq 0) { $rJoin.Checked = $true }

$script:ok = $false
$bGo.Add_Click({
    $name = ($tName.Text -replace '[^\x20-\x7E]', '').Trim(); if (-not $name) { $name = (T 'Joueur' 'Player') }
    try {
        if ($rHost.Checked) {
            if ($maps.Count -eq 0) { Msg (T "Aucune carte dans $mapsDir.`nCréez-en une avec l'Atelier de cartes." "No map in $mapsDir.`nCreate one with the Map Workshop.") 'Warning'; return }
            $m = $maps[$cMap.SelectedIndex]; $mode = @('versus', 'coop', 'equipes')[$cMode.SelectedIndex]
            # villages : humains (dans l'ordre : vous, puis les invités dans l'ordre d'arrivée), ordinateur, absents
            $occ = @(); $teams = @(); $humans = @()
            for ($i = 0; $i -lt 4; $i++) {
                if ($i -lt $m.Villages) { $o = $occVals[$rowsV[$i][1].SelectedIndex] } else { $o = 'o' }
                $occ += $o; $teams += $rowsV[$i][2].SelectedIndex
                if ($o -eq 'h') { $humans += $i }
            }
            if ($humans.Count -lt 1) { Msg (T "Il faut au moins un village « Joueur humain »." "At least one village must be a 'Human player'.") 'Warning'; return }
            $present = @(0..3 | Where-Object { $_ -lt $m.Villages -and $occ[$_] -ne 'a' })
            if ($present.Count -lt 2) { Msg (T "Il faut au moins deux villages dans la partie (humains ou ordinateur)." "The game needs at least two villages (human or computer).") 'Warning'; return }
            if ($mode -eq 'equipes' -and @($present | ForEach-Object { $teams[$_] } | Sort-Object -Unique).Count -lt 2) { Msg (T "En mode équipes, les villages présents doivent former au moins deux équipes." "In teams mode, the villages present must form at least two teams.") 'Warning'; return }
            if ($mode -eq 'coop' -and @($present | Where-Object { $occ[$_] -eq 'o' }).Count -eq 0 -and $humans.Count -eq $present.Count) {
                if ([System.Windows.Forms.MessageBox]::Show((T "Aucun village de l'ordinateur : la coop n'aura pas d'adversaire (seulement les créatures de la carte, s'il y en a). Continuer ?" "No computer village: the coop game will have no opponent (only the map's creatures, if any). Continue?"), (T 'Partie multijoueur' 'Multiplayer Game'), 'YesNo', 'Question') -ne 'Yes') { return } }
            $players = ($humans + @(0..3 | Where-Object { $humans -notcontains $_ })) -join ','
            @("lang=$env:BB_LANG", "role=host", "port=$port", "name=$name", "seats=$($humans.Count)", "mode=$mode", "delay=$($nDelay.Value)",
              "players=$players", "villages=$($occ -join ',')", "teams=$($teams -join ',')", "ai=$($cAI.SelectedIndex)",
              "map=$($m.Chemin)", "slot=savegam9.sav", "disease=$($disVals[$cDis.SelectedIndex])", "gold=$($goldVals[$cGold.SelectedIndex])", "tech=$($techVals[$cTech.SelectedIndex])", "fow=$(if ($chkFow.Checked) { 1 } else { 0 })") | Set-Content $session -Encoding ASCII
            Install-Slot $m.Chemin $m.Fichier
            $nAI = @($present | Where-Object { $occ[$_] -eq 'o' }).Count
            $modeTxt = @('versus', 'coop', (T 'équipes' 'teams'))[$cMode.SelectedIndex]
            $script:info = (T "Vous hébergez « $($m.Nom) » ($modeTxt, $($humans.Count) joueur(s) humain(s)$(if ($nAI) { ", $nAI village(s) de l'ordinateur, niveau " + $cAI.SelectedItem.ToString().Split(' ')[0].ToLower() }))." "You are hosting '$($m.Nom)' ($modeTxt, $($humans.Count) human player(s)$(if ($nAI) { ", $nAI computer village(s), level " + $cAI.SelectedItem.ToString().Split(' ')[0].ToLower() })).")
            if ($mode -eq 'equipes') { $script:info += (T "`nChat d'équipe : tapez /a suivi du message." "`nTeam chat: type /a followed by the message.") }
            $saved.map = $m.Fichier; $saved.mode = $mode; $saved.seats = "$($humans.Count)"; $saved.delay = "$($nDelay.Value)"; $saved.disease = $disVals[$cDis.SelectedIndex]; $saved.gold = $goldVals[$cGold.SelectedIndex]; $saved.tech = $techVals[$cTech.SelectedIndex]; $saved.fow = $(if ($chkFow.Checked) { '1' } else { '0' })
            $saved.villages = $occ -join ','; $saved.teams = $teams -join ','; $saved.ai = "$($cAI.SelectedIndex)"
        } else {
            $h = $tHost.Text.Trim(); if (-not $h) { Msg (T "Indiquez l'adresse de l'hôte." "Enter the host's address.") 'Warning'; return }
            $form.Cursor = [System.Windows.Forms.Cursors]::WaitCursor
            $r = [BBNet]::FetchMap($h, $port, $name)
            $form.Cursor = [System.Windows.Forms.Cursors]::Default
            $file = Join-Path $mapsDir '_reseau_derniere_carte.MIS'
            [System.IO.File]::WriteAllBytes($file, $r.Map)
            $crc = '{0:x8}' -f [BBNet]::Crc32($r.Map)
            @("lang=$env:BB_LANG", "role=client", "host=$h", "port=$port", "name=$name", "mapcrc=$crc", "slot=savegam9.sav") | Set-Content $session -Encoding ASCII
            Install-Slot $file '_reseau_derniere_carte.MIS'
            $mode = @('versus', 'coop', (T 'équipes' 'teams'))[[Math]::Min(2, [int]$r.Mode)]
            $script:info = (T "Carte reçue de l'hôte : « $($r.MapName) » ($mode, $($r.Seats) joueurs)." "Map received from the host: '$($r.MapName)' ($mode, $($r.Seats) players).")
            $saved.host = $h
        }
        $saved.name = $name
        $saved.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content $cfgFile -Encoding UTF8
        $script:ok = $true; $form.Close()
    } catch {
        $form.Cursor = [System.Windows.Forms.Cursors]::Default
        $err = $_.Exception; while ($err.InnerException) { $err = $err.InnerException }
        Msg ((T "Impossible de préparer la partie :`n$($err.Message)`n`n" "Cannot prepare the game:`n$($err.Message)`n`n") +
             (T "Vérifiez que l'hôte a déjà lancé le jeu depuis ce lanceur, et l'adresse saisie." "Check that the host has already started the game from this launcher, and the address entered.")) 'Error'
    }
})
[void]$form.ShowDialog()
if ($script:BBRestart) { Restart-BBLauncher }
if (-not $script:ok) { Restore-Slot; if (Test-Path $session) { Remove-Item $session -Force }; exit 0 }

Msg ((T "$script:info`n`nLe jeu passe l'introduction et charge la carte tout seul.`n" "$script:info`n`nThe game skips the intro and loads the map by itself.`n") +
     (T "La partie démarre quand tous les joueurs ont chargé la carte (message « En attente des autres joueurs... » en attendant).`n`n" "The game starts when all players have loaded the map (message 'Waiting for the other players...' meanwhile).`n`n") +
     (T "Ne sauvegardez pas pendant une partie en réseau." "Do not save during a network game."))
try {
    $p = Start-Process -FilePath $exe -WorkingDirectory $gameDir -PassThru
    $p.WaitForExit()
    try {
        $dur = [int]((Get-Date) - $p.StartTime).TotalSeconds
        Add-Content -Path (Join-Path $gameDir 'mp_log.txt') -Value ((T "lanceur : jeu ferme apres {0} s, code de sortie {1}" "launcher: game closed after {0} s, exit code {1}") -f $dur, $p.ExitCode)
    } catch {}
    # rapport de fin de partie écrit par le module : copié dans mp_tools\resultats et ouvert dans le navigateur
    try {
        $rep = Join-Path $gameDir 'mp_resultats.html'
        if ((Test-Path $rep) -and ((Get-Item $rep).LastWriteTime -ge $p.StartTime)) {
            $dir = Join-Path $here 'resultats'
            if (-not (Test-Path $dir)) { New-Item -ItemType Directory $dir | Out-Null }
            $dst = Join-Path $dir ('partie_{0}.html' -f (Get-Date -Format 'yyyy-MM-dd_HH-mm'))
            Copy-Item $rep $dst -Force
            $st = Join-Path $gameDir 'mp_stats.txt'
            if (Test-Path $st) { Copy-Item $st ($dst -replace '\.html$', '.txt') -Force }
            Start-Process $dst
        }
    } catch {}
} finally {
    Restore-Slot
    if (Test-Path $session) { Remove-Item $session -Force }
}
