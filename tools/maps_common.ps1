# Beasts & Bumpkins - fonctions communes aux lanceurs (Partie multijoueur, Partie en ligne, Jouer une carte) :
# liste des cartes du dossier cartes\ (la plus récente d'abord), fiche écrite par l'Atelier (<carte>.json) et aperçu.
# Les cartes ne sont que lues : rien n'est modifié.

# Windows PowerShell 5.1 (celui de Windows) ; la seconde liste ne sert qu'aux essais avec PowerShell 7
$bbRefs = $(if ($PSVersionTable.PSEdition -eq 'Core') { @('System.Drawing.Common', 'System.Drawing.Primitives', 'System.Collections', 'System.Runtime', 'System.Text.Encoding.CodePages', 'System.ComponentModel.Primitives', 'System.Private.Windows.Core') } else { @('System.Drawing') })
if (-not ('BBCarte' -as [type])) {
Add-Type -ReferencedAssemblies $bbRefs -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
public class BBCarte {
    public string Nom = "";
    public int[] Villages = new int[5];          // drapeaux de propriété (type 98) par joueur 0..4
    public byte[] Tuiles = new byte[192 * 192];
    public byte[] Routes = new byte[192 * 192];
    public List<int[]> Objets = new List<int[]>(); // x, y, propriétaire, type
    static byte[] Rle(byte[] b, int o, int len, int n) {
        byte[] d = new byte[n]; int i = o, k = 0, end = o + len;
        while (k < n && i < end) { byte x = b[i++]; if (x != 0) d[k++] = x; else { int z = b[i++]; k += z; } }
        return d;
    }
    public static BBCarte Lire(byte[] b) {
        BBCarte c = new BBCarte();
        c.Nom = System.Text.Encoding.GetEncoding(1252).GetString(b, 8, 64).Split('\0')[0];
        int o = 8 + 64; int w = b[o], h = b[o + 1]; o += 2;
        for (int y = 0; y < h; y++) {
            int L = (int)BitConverter.ToUInt32(b, o); o += 4;
            byte[] row = Rle(b, o, L, w * 12); o += L;
            if (y < 192) for (int x = 0; x < w && x < 192; x++) { c.Tuiles[y * 192 + x] = row[x * 12]; c.Routes[y * 192 + x] = row[x * 12 + 1]; }
        }
        o += 8; int n = (int)BitConverter.ToUInt32(b, o); o += 4;
        for (int i = 0; i < n; i++) {
            if (b[o++] == 0) continue;
            int L = (int)BitConverter.ToUInt32(b, o); o += 4;
            byte[] d = Rle(b, o, L, 0x13A); o += L;
            if (BitConverter.ToUInt32(d, 0xEC) != 0) o += d[0xF0];
            if (d[0xD4] == 0x62) o += 0x20;
            if (BitConverter.ToUInt32(d, 0x38) != 0) o += 2;
            if (d[0xD4] == 98 && d[0xF7] < 5) c.Villages[d[0xF7]]++;
            c.Objets.Add(new int[] { d[0xD8], d[0xD9], d[0xF7], d[0xD4] });
        }
        return c;
    }
    // couleurs : mêmes familles de sols que l'aperçu de l'Atelier
    static Color Sol(int t) {
        if (t == 6 || t == 7) return Color.FromArgb(52, 88, 170);
        if (t >= 10 && t <= 26) return Color.FromArgb(150, 170, 190);
        if (t == 200 || t == 201) return Color.FromArgb(28, 82, 36);
        if (t >= 202 && t <= 217) return Color.FromArgb(54, 110, 56);
        if (t >= 227 && t <= 231) return Color.FromArgb(120, 118, 112);
        if (t >= 98 && t <= 113) return Color.FromArgb(160, 158, 150);
        if ((t >= 53 && t <= 58) || (t >= 81 && t <= 96)) return Color.FromArgb(150, 190, 95);
        if (t == 131 || (t >= 115 && t <= 130)) return Color.FromArgb(185, 120, 60);
        if (t >= 63 && t <= 79) return Color.FromArgb(215, 195, 130);
        return Color.FromArgb(110, 170, 80);
    }
    public static readonly Color[] Joueurs = { Color.FromArgb(230, 50, 50), Color.FromArgb(60, 110, 255), Color.FromArgb(50, 200, 50), Color.FromArgb(255, 200, 50) };
    // aperçu : terrain, routes, bâtiments et habitants de chaque village, numéro du village sur son drapeau
    public static Bitmap Apercu(BBCarte c, int taille) {
        Bitmap s = new Bitmap(192, 192);
        for (int y = 0; y < 192; y++) for (int x = 0; x < 192; x++) {
            int i = y * 192 + x;
            s.SetPixel(x, y, c.Routes[i] != 0 ? Color.FromArgb(154, 143, 122) : Sol(c.Tuiles[i]));
        }
        foreach (int[] ob in c.Objets) if (ob[2] < 4 && ob[0] < 192 && ob[1] < 192) {
            Color k = Joueurs[ob[2]];
            s.SetPixel(ob[0], ob[1], Color.FromArgb((k.R + 255) / 2, (k.G + 255) / 2, (k.B + 255) / 2));
        }
        Bitmap r = new Bitmap(taille, taille); float f = taille / 192f;
        using (Graphics g = Graphics.FromImage(r)) {
            g.InterpolationMode = InterpolationMode.NearestNeighbor; g.PixelOffsetMode = PixelOffsetMode.Half;
            g.DrawImage(s, 0, 0, taille, taille);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using (Font fo = new Font("Segoe UI", 9f, FontStyle.Bold)) {
                foreach (int[] ob in c.Objets) if (ob[3] == 98 && ob[2] < 4) {
                    float cx = (ob[0] + 0.5f) * f, cy = (ob[1] + 0.5f) * f;
                    using (SolidBrush br = new SolidBrush(Joueurs[ob[2]])) g.FillEllipse(br, cx - 8, cy - 8, 16, 16);
                    g.DrawEllipse(Pens.Black, cx - 8, cy - 8, 16, 16);
                    string t = (ob[2] + 1).ToString(); SizeF sz = g.MeasureString(t, fo);
                    g.DrawString(t, fo, Brushes.Black, cx - sz.Width / 2 + 0.5f, cy - sz.Height / 2 + 0.5f);
                    g.DrawString(t, fo, Brushes.White, cx - sz.Width / 2, cy - sz.Height / 2);
                }
            }
        }
        s.Dispose();
        return r;
    }
}
'@
}

# Cartes du dossier, la plus récente d'abord. Villages = joueurs 0..3 consécutifs ayant un drapeau de propriété.
function Get-CartesListe([string]$dir) {
    $list = @()
    foreach ($f in Get-ChildItem $dir -File | Where-Object { $_.Extension -match '^\.(mis|sav)$' -and $_.Name -notlike '_*' } | Sort-Object LastWriteTime -Descending) {
        $b = [System.IO.File]::ReadAllBytes($f.FullName)
        if ($b.Length -lt 80) { continue }
        $magic = [System.Text.Encoding]::ASCII.GetString($b, 0, 8)
        if ($magic -notmatch '^MAPV1\.2\d$') { continue }
        $c = $null; try { $c = [BBCarte]::Lire($b) } catch {}
        $nv = 4; if ($c) { $nv = 0; while ($nv -lt 4 -and $c.Villages[$nv] -gt 0) { $nv++ } }
        $fiche = $null; $fj = [System.IO.Path]::ChangeExtension($f.FullName, '.json')
        if (Test-Path -LiteralPath $fj) { try { $fiche = Get-Content -LiteralPath $fj -Raw -Encoding UTF8 | ConvertFrom-Json } catch {} }
        $list += [pscustomobject]@{ Nom = [System.Text.Encoding]::GetEncoding(1252).GetString($b, 8, 64).Split([char]0)[0]; Fichier = $f.Name; Chemin = $f.FullName
            Version = $magic.Substring(4); Villages = $nv; Date = $f.LastWriteTime; Fiche = $fiche; Carte = $c; Nouvelle = $false }
    }
    return , $list
}

# Carte proposée : la plus récente si elle a été enregistrée depuis la dernière utilisation du lanceur, sinon la dernière jouée.
function Select-CarteDefaut($maps, [string]$saved, [string]$cfg) {
    if ($maps.Count -eq 0) { return -1 }
    $since = $(if (Test-Path $cfg) { (Get-Item $cfg).LastWriteTime } else { [datetime]::MinValue })
    foreach ($m in $maps) { $m.Nouvelle = ($m.Date -gt $since -and (Test-Path $cfg)) }
    if ($maps[0].Date -gt $since) { return 0 }
    return [Math]::Max(0, [array]::IndexOf(@($maps | ForEach-Object Fichier), $saved))
}

function Format-CarteItem($m) {
    $v = $(if ($m.Villages -lt 2) { (T "$($m.Villages) village : non jouable à plusieurs" "$($m.Villages) village: not playable with several players") } else { (T "$($m.Villages) villages" "$($m.Villages) villages") })
    (T "$(if ($m.Nouvelle) { '[nouvelle] ' })$($m.Nom)  ($($m.Fichier), $v)" "$(if ($m.Nouvelle) { '[new] ' })$($m.Nom)  ($($m.Fichier), $v)")
}

# Zone d'aperçu (image 240 × 240 et description) ; Show-ApercuCarte la remplit pour une carte.
function New-ApercuCarte($parent, [int]$x, [int]$y, [int]$hTexte = 190) {
    $pb = New-Object Windows.Forms.PictureBox; $pb.SetBounds($x, $y, 242, 242); $pb.BorderStyle = 'FixedSingle'; $pb.BackColor = [System.Drawing.Color]::FromArgb(34, 34, 34); $parent.Controls.Add($pb)
    $lb = New-Object Windows.Forms.Label; $lb.SetBounds($x, $y + 248, 242, $hTexte); $parent.Controls.Add($lb)
    @{ Image = $pb; Texte = $lb }
}
function Show-ApercuCarte($ap, $m) {
    $old = $ap.Image.Image; $ap.Image.Image = $null; if ($old) { $old.Dispose() }
    if (-not $m) { $ap.Texte.Text = ''; return }
    if ($m.Carte) { try { $ap.Image.Image = [BBCarte]::Apercu($m.Carte, 240) } catch {} }
    $t = @("$($m.Nom)")
    $t += $(if ($m.Villages -lt 2) { (T "$($m.Villages) village : il en faut au moins 2 pour une partie à plusieurs." "$($m.Villages) village: a game with several players needs at least 2.") } else { (T "$($m.Villages) villages (numérotés sur l'aperçu)" "$($m.Villages) villages (numbered on the preview)") })
    $fi = $m.Fiche
    if ($fi -and $fi.generee) {
        $t += (T "Générée : $($fi.terrain)" "Generated: $($fi.terrain)")
        if ($fi.symetrie) { $t += (T "Symétrie : $($fi.symetrie)" "Symmetry: $($fi.symetrie)") }
        if ($fi.equipes) { $t += (T "Équipes : villages $((@(0..3 | Where-Object { $_ -lt @($fi.equipes).Count -and @($fi.equipes)[$_] -eq 0 } | ForEach-Object { $_ + 1 })) -join ' et ') contre $((@(0..3 | Where-Object { $_ -lt @($fi.equipes).Count -and @($fi.equipes)[$_] -ne 0 } | ForEach-Object { $_ + 1 })) -join ' et ')" "Teams: villages $((@(0..3 | Where-Object { $_ -lt @($fi.equipes).Count -and @($fi.equipes)[$_] -eq 0 } | ForEach-Object { $_ + 1 })) -join ' and ') against $((@(0..3 | Where-Object { $_ -lt @($fi.equipes).Count -and @($fi.equipes)[$_] -ne 0 } | ForEach-Object { $_ + 1 })) -join ' and ')") }
        if ($fi.allies) { $t += (T "Alliés à $($fi.allies) cases, adversaires voisins à $($fi.distance)" "Allies $($fi.allies) tiles apart, neighbouring opponents at $($fi.distance)") }
        elseif ($fi.distance) { $t += (T "Villages voisins à $($fi.distance) cases" "Neighbouring villages $($fi.distance) tiles apart") }
        if ($fi.retouchee) { $t += (T "Retouchée à la main après génération" "Edited by hand after generation") }
    } elseif ($fi) { $t += (T "Faite à la main dans l'Atelier" "Made by hand in the Map Workshop") }
    $t += (T "Enregistrée le $($m.Date.ToString('dd/MM/yyyy à HH:mm'))" "Saved on $($m.Date.ToString('yyyy-MM-dd HH:mm'))")
    $ap.Texte.Text = $t -join "`n"
}
