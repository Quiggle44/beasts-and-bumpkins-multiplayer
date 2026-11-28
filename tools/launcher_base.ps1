# Beasts & Bumpkins multiplayer - shared start of every launcher (dot-sourced first).
# - Language: English or French. Taken from mp_tools\lang.cfg ("en" or "fr") when present,
#   otherwise from the Windows display language (French -> French, anything else -> English).
#   T 'texte français' 'English text' returns the text of the current language.
#   The language is passed to dsound.dll through the BB_LANG variable and the lang= line of mp_session.ini.
# - Maps folder: <game>\maps, or <game>\cartes when only that one exists (older installs).

$script:BBLangFile = Join-Path $PSScriptRoot 'lang.cfg'
$script:BBMain = $MyInvocation.PSCommandPath      # launcher that loaded this file (to reopen it)
$script:BBRestart = $false
$script:BBEn = $true
try {
    $l = ''
    if (Test-Path $script:BBLangFile) { $l = ([string](Get-Content $script:BBLangFile -TotalCount 1)).Trim().ToLower() }
    if ($l -eq 'fr' -or $l -eq 'en') { $script:BBEn = ($l -eq 'en') }
    else { $script:BBEn = ([System.Globalization.CultureInfo]::CurrentUICulture.TwoLetterISOLanguageName -ne 'fr') }
} catch {}
$env:BB_LANG = $(if ($script:BBEn) { 'en' } else { 'fr' })

function T([string]$fr, [string]$en) { if ($script:BBEn) { $en } else { $fr } }

function Get-BBMapsDir([string]$gameDir) {
    $en = Join-Path $gameDir 'maps'; $fr = Join-Path $gameDir 'cartes'
    if (Test-Path $en) { return $en }
    if (Test-Path $fr) { return $fr }
    return $en
}

# Button that switches the language: the launcher closes and reopens in the other language.
function Add-LangButton($form, [int]$x, [int]$y) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $(if ($script:BBEn) { 'Français' } else { 'English' }); $b.SetBounds($x, $y, 90, 26)
    $b.Add_Click({
        try { Set-Content -Path $script:BBLangFile -Value $(if ($script:BBEn) { 'fr' } else { 'en' }) -Encoding ASCII } catch {}
        $script:BBRestart = $true; $this.FindForm().Close()
    })
    $form.Controls.Add($b); $b.BringToFront()
    return $b
}
function Restart-BBLauncher {
    Start-Process powershell.exe -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$script:BBMain`"")
    exit 0
}
