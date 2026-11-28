# Beasts & Bumpkins - partie EN LIGNE (par Internet) : héberger ou rejoindre.
#
# Mêmes parties que « Partie-multijoueur » (versus, coop, équipes, ordinateur), avec en plus :
# - Hôte : ouverture automatique du port sur la box (UPnP), refermé à la fin de la partie ;
#   adresse publique à donner aux amis (bouton « Copier ») ; détection des connexions qui ne
#   peuvent pas être jointes depuis Internet (adresse partagée par l'opérateur, double box).
# - Invité : adresse de l'hôte sous la forme IP:port.
# - Délai réseau par défaut : 8 tours (adapté à Internet).
# Les fichiers du jeu et les missions ne sont jamais modifiés.
#
# Utilisation : double-cliquez « Partie-en-ligne.bat » (dossier mp_tools).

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
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;

// Ouverture d'un port sur la box (UPnP IGD) : découverte SSDP, puis SOAP sur le service
// WANIPConnection / WANPPPConnection. Compatible C# 5 (Windows PowerShell 5.1).
public class BBUpnp {
    public string Log = "";
    public string LocalIP = "";
    public string Gateway = "";
    public string Model = "";
    string ctrl, svc;

    void L(string s) { Log += s + "\r\n"; }

    public bool Discover(int timeoutMs) {
        string[] targets = {
            "urn:schemas-upnp-org:device:InternetGatewayDevice:1",
            "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
            "urn:schemas-upnp-org:service:WANIPConnection:1",
            "urn:schemas-upnp-org:service:WANIPConnection:2",
            "urn:schemas-upnp-org:service:WANPPPConnection:1" };
        List<string> locs = new List<string>();
        using (UdpClient u = new UdpClient(0)) {
            u.Client.ReceiveTimeout = 400;
            IPEndPoint mc = new IPEndPoint(IPAddress.Parse("239.255.255.250"), 1900);
            foreach (string st in targets) {
                byte[] q = Encoding.ASCII.GetBytes("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: " + st + "\r\n\r\n");
                try { u.Send(q, q.Length, mc); } catch (Exception e) { L("envoi SSDP impossible : " + e.Message); }
            }
            DateTime end = DateTime.Now.AddMilliseconds(timeoutMs);
            while (DateTime.Now < end) {
                try {
                    IPEndPoint from = null; byte[] r = u.Receive(ref from);
                    string t = Encoding.ASCII.GetString(r);
                    Match m = Regex.Match(t, @"(?im)^location:\s*(\S+)\s*$");
                    if (m.Success && !locs.Contains(m.Groups[1].Value)) { locs.Add(m.Groups[1].Value); L((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "answer from " : "réponse de ") + from.Address + " : " + m.Groups[1].Value); }
                } catch (SocketException) { }
            }
        }
        if (locs.Count == 0) { L((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "no UPnP router answered" : "aucune box UPnP n'a répondu")); return false; }
        foreach (string loc in locs) {
            try {
                string xml = Get(loc);
                Uri u = new Uri(loc);
                Match mm = Regex.Match(xml, @"<modelName>\s*([^<]*)</modelName>", RegexOptions.IgnoreCase);
                Match fn = Regex.Match(xml, @"<friendlyName>\s*([^<]*)</friendlyName>", RegexOptions.IgnoreCase);
                string baseUrl = u.Scheme + "://" + u.Authority;
                Match ub = Regex.Match(xml, @"<URLBase>\s*([^<]*)</URLBase>", RegexOptions.IgnoreCase);
                if (ub.Success && ub.Groups[1].Value.Trim().Length > 0) baseUrl = ub.Groups[1].Value.Trim().TrimEnd('/');
                foreach (Match sv in Regex.Matches(xml, @"<service>(.*?)</service>", RegexOptions.Singleline | RegexOptions.IgnoreCase)) {
                    string b = sv.Groups[1].Value;
                    Match ty = Regex.Match(b, @"<serviceType>\s*([^<]*)</serviceType>", RegexOptions.IgnoreCase);
                    Match cu = Regex.Match(b, @"<controlURL>\s*([^<]*)</controlURL>", RegexOptions.IgnoreCase);
                    if (!ty.Success || !cu.Success) continue;
                    string t = ty.Groups[1].Value.Trim();
                    if (t.IndexOf("WANIPConnection", StringComparison.OrdinalIgnoreCase) < 0 && t.IndexOf("WANPPPConnection", StringComparison.OrdinalIgnoreCase) < 0) continue;
                    string c = cu.Groups[1].Value.Trim();
                    ctrl = c.StartsWith("http", StringComparison.OrdinalIgnoreCase) ? c : baseUrl + (c.StartsWith("/") ? "" : "/") + c;
                    svc = t; Gateway = u.Host;
                    Model = (fn.Success ? fn.Groups[1].Value.Trim() : "") + (mm.Success ? " (" + mm.Groups[1].Value.Trim() + ")" : "");
                    LocalIP = LocalFor(u.Host, u.Port);
                    L("service " + svc + " : " + ctrl + ", ce PC : " + LocalIP);
                    return true;
                }
            } catch (Exception e) { L("description illisible (" + loc + ") : " + e.Message); }
        }
        L((System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the router answers but does not offer port opening" : "la box répond mais ne propose pas l'ouverture de ports"));
        return false;
    }

    static string LocalFor(string host, int port) {
        using (Socket s = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp)) {
            s.Connect(host, port > 0 ? port : 80);
            return ((IPEndPoint)s.LocalEndPoint).Address.ToString();
        }
    }

    static string Get(string url) {
        HttpWebRequest q = (HttpWebRequest)WebRequest.Create(url);
        q.Timeout = 4000; q.Proxy = null;
        using (WebResponse r = q.GetResponse()) using (StreamReader sr = new StreamReader(r.GetResponseStream())) return sr.ReadToEnd();
    }

    // Appel SOAP ; renvoie la réponse, ou lève une exception avec le code d'erreur UPnP.
    string Soap(string action, string args) {
        string body = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>" +
                      "<u:" + action + " xmlns:u=\"" + svc + "\">" + args + "</u:" + action + "></s:Body></s:Envelope>";
        byte[] b = Encoding.UTF8.GetBytes(body);
        HttpWebRequest q = (HttpWebRequest)WebRequest.Create(ctrl);
        q.Method = "POST"; q.Timeout = 5000; q.Proxy = null;
        q.ContentType = "text/xml; charset=\"utf-8\"";
        q.Headers.Add("SOAPAction", "\"" + svc + "#" + action + "\"");
        q.ContentLength = b.Length;
        using (Stream s = q.GetRequestStream()) s.Write(b, 0, b.Length);
        try {
            using (WebResponse r = q.GetResponse()) using (StreamReader sr = new StreamReader(r.GetResponseStream())) return sr.ReadToEnd();
        } catch (WebException e) {
            string t = "";
            if (e.Response != null) using (StreamReader sr = new StreamReader(e.Response.GetResponseStream())) t = sr.ReadToEnd();
            Match c = Regex.Match(t, @"<errorCode>\s*(\d+)\s*</errorCode>");
            Match d = Regex.Match(t, @"<errorDescription>\s*([^<]*)</errorDescription>");
            throw new UpnpError(c.Success ? int.Parse(c.Groups[1].Value) : 0, d.Success ? d.Groups[1].Value : e.Message);
        }
    }

    public class UpnpError : Exception { public int Code; public UpnpError(int c, string m) : base(m) { Code = c; } }

    public string ExternalIP() {
        string r = Soap("GetExternalIPAddress", "");
        Match m = Regex.Match(r, @"<NewExternalIPAddress>\s*([^<]*)</NewExternalIPAddress>");
        return m.Success ? m.Groups[1].Value.Trim() : "";
    }

    string AddArgs(int port, string desc, int lease) {
        return "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + port + "</NewExternalPort><NewProtocol>TCP</NewProtocol>" +
               "<NewInternalPort>" + port + "</NewInternalPort><NewInternalClient>" + LocalIP + "</NewInternalClient>" +
               "<NewEnabled>1</NewEnabled><NewPortMappingDescription>" + SecurityElement(desc) + "</NewPortMappingDescription>" +
               "<NewLeaseDuration>" + lease + "</NewLeaseDuration>";
    }
    static string SecurityElement(string s) { return s.Replace("&", "&amp;").Replace("<", "&lt;").Replace(">", "&gt;"); }

    // Ouvre le port (bail de 6 h, ou permanent si la box n'accepte que ça) ; renvoie "" ou le message d'erreur.
    public string Open(int port, string desc) {
        bool fritz = Model.IndexOf("FRITZ", StringComparison.OrdinalIgnoreCase) >= 0;
        for (int attempt = 0; attempt < 2; attempt++) {
            int[] leases = { 21600, 0 };
            foreach (int lease in leases) {
                try { Soap("AddPortMapping", AddArgs(port, desc, lease)); L("port " + port + " ouvert vers " + LocalIP + " (bail " + lease + " s)"); return ""; }
                catch (UpnpError e) {
                    L("AddPortMapping (bail " + lease + ") : erreur " + e.Code + " " + e.Message);
                    if (e.Code == 725) continue;                                 // OnlyPermanentLeasesSupported
                    if (e.Code == 403 && attempt == 0) {                         // souvent : ancienne redirection encore active
                        try { Close(port); } catch (Exception) { }
                        System.Threading.Thread.Sleep(500); goto again;
                    }
                    if (e.Code == 606 || e.Code == 401)
                        return fritz ? (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the FRITZ!Box refuses changes through UPnP. In its interface: Home Network > Network > Network Settings, tick “Permit access for applications” and “Transmit status information over UPnP”" : "la FRITZ!Box refuse les changements par UPnP. Dans son interface : Réseau domestique > Réseau > Paramètres réseau, cochez « Autoriser l'accès pour des applications » et « Transmettre l'état via UPnP »")
                                     : (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the router refuses automatic port opening (UPnP disabled or read-only)" : "la box refuse l'ouverture automatique de ports (UPnP désactivé ou en lecture seule)");
                    if (e.Code == 403)
                        return fritz ? (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the FRITZ!Box does not allow this PC to open ports. In its interface: Internet > Permit Access > Port Sharing, edit this PC and tick “Permit independent port sharing for this device”" : "la FRITZ!Box n'autorise pas ce PC à ouvrir des ports. Dans son interface : Internet > Partages > Partages de ports, modifiez ce PC et cochez « Autoriser le partage de port indépendant pour cet appareil »")
                                     : (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the router does not allow this PC to open ports (error 403)" : "la box n'autorise pas ce PC à ouvrir des ports (erreur 403)");
                    if (e.Code == 718) return (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "port " : "le port ") + port + (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? " is already forwarded to another device on the network: choose another port" : " est déjà redirigé vers un autre appareil du réseau : choisissez un autre port");
                    return "erreur UPnP " + e.Code + " : " + e.Message;
                }
                catch (Exception e) { return e.Message; }
            }
            return (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the router does not accept this port opening" : "la box n'accepte pas cette ouverture de port");
        again: ;
        }
        return (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "the router does not accept this port opening" : "la box n'accepte pas cette ouverture de port");
    }

    public void Close(int port) {
        Soap("DeletePortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + port + "</NewExternalPort><NewProtocol>TCP</NewProtocol>");
        L("port " + port + (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? " closed" : " refermé"));
    }

    // Adresse privée ou partagée par l'opérateur (CGNAT 100.64.0.0/10) : injoignable depuis Internet.
    public static bool IsPrivate(string ip) {
        IPAddress a; if (!IPAddress.TryParse(ip, out a) || a.AddressFamily != AddressFamily.InterNetwork) return true;
        byte[] b = a.GetAddressBytes();
        return b[0] == 10 || b[0] == 127 || b[0] == 0 || (b[0] == 172 && b[1] >= 16 && b[1] < 32) || (b[0] == 192 && b[1] == 168) ||
               (b[0] == 100 && b[1] >= 64 && b[1] < 128) || (b[0] == 169 && b[1] == 254);
    }

    // Adresse publique vue d'Internet (service web), "" si indisponible.
    public static string PublicIP() {
        try { ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072; } catch { }   // TLS 1.2 (Windows PowerShell 5.1)
        string[] urls = { "https://api.ipify.org", "https://ifconfig.me/ip", "https://icanhazip.com" };
        foreach (string url in urls) {
            try {
                HttpWebRequest q = (HttpWebRequest)WebRequest.Create(url); q.Timeout = 4000; q.UserAgent = "curl/8";
                using (WebResponse r = q.GetResponse()) using (StreamReader sr = new StreamReader(r.GetResponseStream())) {
                    string t = sr.ReadToEnd().Trim(); IPAddress a;
                    if (IPAddress.TryParse(t, out a) && a.AddressFamily == AddressFamily.InterNetwork) return t;
                }
            } catch { }
        }
        return "";
    }

    // Essai de connexion à l'adresse publique depuis ce PC, port écouté le temps du test.
    // Réussi : le port est joignable. Échec : pas concluant (beaucoup de box refusent ce « retour »).
    public static bool LoopTest(string ip, int port, out string why) {
        why = "";
        TcpListener ls = null;
        try { ls = new TcpListener(IPAddress.Any, port); ls.Start(); }
        catch (Exception e) { why = "port " + port + (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? " already in use on this PC (" : " déjà utilisé sur ce PC (") + e.Message + ")"; return false; }
        try {
            using (TcpClient c = new TcpClient()) {
                IAsyncResult ar = c.BeginConnect(ip, port, null, null);
                if (!ar.AsyncWaitHandle.WaitOne(3000)) { why = (System.Environment.GetEnvironmentVariable("BB_LANG") == "en" ? "no answer" : "pas de réponse"); return false; }
                c.EndConnect(ar);
                return true;
            }
        } catch (Exception e) { why = e.Message; return false; }
        finally { ls.Stop(); }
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
$cfgFile  = Join-Path $here 'online.cfg'
$port     = 47621

function Msg([string]$t, [string]$icon = 'Information') { [System.Windows.Forms.MessageBox]::Show($t, (T 'Partie en ligne' 'Online Game'), 'OK', $icon) | Out-Null }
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
$saved = @{ name = $env:USERNAME; host = ''; mode = 'versus'; seats = '2'; map = ''; delay = '8'; disease = 'carte'; gold = 'carte'; tech = 'carte'; port = '47621'; fow = '1'; villages = 'h,h,o,o'; teams = '0,1,0,1'; ai = '2' }
if (Test-Path $cfgFile) { foreach ($l in Get-Content $cfgFile) { if ($l -match '^([^=]+)=(.*)$') { $saved[$matches[1]] = $matches[2] } } }
$pv = 0; if ([int]::TryParse($saved.port, [ref]$pv) -and $pv -ge 1024 -and $pv -le 65535) { $port = $pv }

# cartes disponibles : la plus récente d'abord, avec leur fiche (cartes_commun.ps1)
. (Join-Path $here 'maps_common.ps1')
$maps = Get-CartesListe $mapsDir
$defMap = Select-CarteDefaut $maps $saved.map $cfgFile

# ---------------------------------------------------------------- fenêtre
$form = New-Object Windows.Forms.Form
$form.Text = (T 'Partie en ligne - Beasts & Bumpkins' 'Online Game - Beasts & Bumpkins'); $form.ClientSize = New-Object Drawing.Size(816, 794)
$null = Add-LangButton $form 712 10
$form.StartPosition = 'CenterScreen'; $form.Font = New-Object Drawing.Font('Segoe UI', 10); $form.FormBorderStyle = 'FixedDialog'; $form.MaximizeBox = $false
function Add-FormLabel($t, $x, $y, $w = 160) { $l = New-Object Windows.Forms.Label; $l.Text = $t; $l.SetBounds($x, $y + 3, $w, 24); $form.Controls.Add($l); $l }

Add-FormLabel (T 'Votre nom' 'Your name') 16 14 | Out-Null
$tName = New-Object Windows.Forms.TextBox; $tName.SetBounds(180, 14, 200, 26); $tName.MaxLength = 31; $tName.Text = $saved.name; $form.Controls.Add($tName)

$rHost = New-Object Windows.Forms.RadioButton; $rHost.Text = (T 'Héberger la partie' 'Host the game'); $rHost.SetBounds(16, 54, 250, 26); $rHost.Checked = $true; $form.Controls.Add($rHost)
$rJoin = New-Object Windows.Forms.RadioButton; $rJoin.Text = (T 'Rejoindre une partie' 'Join a game'); $rJoin.SetBounds(280, 54, 250, 26); $form.Controls.Add($rJoin)

$gHost = New-Object Windows.Forms.GroupBox; $gHost.Text = (T 'Hôte' 'Host'); $gHost.SetBounds(16, 88, 528, 570); $form.Controls.Add($gHost)
function Add-GroupLabel($t, $x, $y) { $l = New-Object Windows.Forms.Label; $l.Text = $t; $l.SetBounds($x, $y + 3, 150, 24); $gHost.Controls.Add($l) }
Add-GroupLabel (T 'Carte' 'Map') 12 28
$cMap = New-Object Windows.Forms.ComboBox; $cMap.DropDownStyle = 'DropDownList'; $cMap.SetBounds(164, 28, 350, 26); $gHost.Controls.Add($cMap)
foreach ($m in $maps) { [void]$cMap.Items.Add((Format-CarteItem $m)) }
# aperçu de la carte choisie (terrain, routes, villages numérotés) et sa fiche
$apT = Add-FormLabel (T 'Aperçu de la carte' 'Map preview') 558 66 240
$ap = New-ApercuCarte $form 558 96 330   # le texte s'arrête au-dessus des boutons Lancer / Annuler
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
$hint = New-Object Windows.Forms.Label; $hint.SetBounds(232, 276, 290, 26); $hint.Text = (T '8 à 12 par Internet (plus = plus fluide, ordres un peu plus lents)' '8 to 12 over the Internet (more = smoother, orders a little slower)'); $hint.ForeColor = [System.Drawing.Color]::DimGray; $gHost.Controls.Add($hint)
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
Add-GroupLabel (T 'Port (TCP)' 'Port (TCP)') 12 416
$nPort = New-Object Windows.Forms.NumericUpDown; $nPort.Minimum = 1024; $nPort.Maximum = 65535; $nPort.Value = $port; $nPort.SetBounds(164, 416, 80, 26); $gHost.Controls.Add($nPort)
$bNet = New-Object Windows.Forms.Button; $bNet.Text = (T 'Préparer la connexion' 'Prepare the connection'); $bNet.SetBounds(254, 414, 170, 30); $gHost.Controls.Add($bNet)
$bCopy = New-Object Windows.Forms.Button; $bCopy.Text = (T 'Copier l''adresse' 'Copy the address'); $bCopy.SetBounds(428, 414, 88, 30); $bCopy.Enabled = $false; $gHost.Controls.Add($bCopy)
$lNet = New-Object Windows.Forms.Label; $lNet.SetBounds(12, 450, 504, 112)
$lNet.Text = (T "Cliquez « Préparer la connexion » : le lanceur ouvre le port sur votre box (UPnP) et trouve l'adresse à donner à vos amis. (Fait aussi automatiquement au lancement.)" "Click 'Prepare the connection': the launcher opens the port on your router (UPnP) and finds the address to give to your friends. (Also done automatically at launch.)")
$gHost.Controls.Add($lNet)
$script:up = $null; $script:mapped = 0; $script:addr = ''; $script:netDone = $false
function Prepare-Net {
    $pt = [int]$nPort.Value
    if ($script:mapped -and $script:mapped -ne $pt -and $script:up) { try { $script:up.Close($script:mapped) } catch {} ; $script:mapped = 0 }
    $form.Cursor = [System.Windows.Forms.Cursors]::WaitCursor; $lNet.Text = (T 'Recherche de la box et de votre adresse publique...' 'Looking for the router and your public address...'); $form.Refresh()
    $lines = @(); $warn = $false
    $pub = [BBUpnp]::PublicIP()
    $u = New-Object BBUpnp; $ext = ''
    if ($u.Discover(2500)) {
        try { $ext = $u.ExternalIP() } catch {}
        $err = $u.Open($pt, 'Beasts & Bumpkins (bbnet)')
        if (-not $err) { $script:up = $u; $script:mapped = $pt; $lines += (T "OK : port $pt ouvert sur la box $($u.Model) vers ce PC ($($u.LocalIP)) ; il sera refermé à la fin." "OK: port $pt opened on the router $($u.Model) to this PC ($($u.LocalIP)); it will be closed at the end.") }
        else { $warn = $true; $lines += (T "Ouverture automatique impossible : $err. Ouvrez le port TCP $pt vers $($u.LocalIP) dans l'interface de la box (redirection de port)." "Automatic opening impossible: $err. Open TCP port $pt to $($u.LocalIP) in the router's interface (port forwarding).") }
        if ($ext -and [BBUpnp]::IsPrivate($ext)) { $warn = $true; $lines += (T "Attention : la box n'a pas d'adresse publique à elle ($ext). Votre opérateur partage l'adresse (CGNAT) ou il y a une deuxième box devant : vos amis ne pourront pas vous joindre. Solution : réseau virtuel (Tailscale, ZeroTier, Radmin VPN)." "Warning: the router has no public address of its own ($ext). Your provider shares the address (CGNAT) or there is a second router in front: your friends will not be able to reach you. Solution: a virtual network (Tailscale, ZeroTier, Radmin VPN).") }
        elseif ($pub -and $ext -and $ext -ne $pub) { $warn = $true; $lines += (T "Attention : l'adresse de la box ($ext) n'est pas celle vue d'Internet ($pub) : deuxième routeur ou CGNAT probable." "Warning: the router's address ($ext) is not the one seen from the Internet ($pub): a second router or CGNAT is likely.") }
    } else {
        $warn = $true
        $lines += (T "Aucune box compatible UPnP n'a répondu (UPnP désactivé sur la box ?). Activez-le dans l'interface de la box, ou ouvrez le port TCP $pt vers ce PC à la main." "No UPnP-compatible router answered (UPnP disabled on the router?). Enable it in the router's interface, or open TCP port $pt to this PC by hand.")
    }
    if (-not $pub) { $pub = $ext }
    if ($pub -and -not [BBUpnp]::IsPrivate($pub)) {
        $script:addr = "${pub}:$pt"; $bCopy.Enabled = $true
        $lines = @((T "Adresse à donner à vos amis : $($script:addr)" "Address to give to your friends: $($script:addr)")) + $lines
        if ($script:mapped) {
            $why = ''
            if ([BBUpnp]::LoopTest($pub, $pt, [ref]$why)) { $lines += (T 'Test depuis ce PC : le port répond depuis Internet.' 'Test from this PC: the port answers from the Internet.') }
            else { $lines += (T "Test depuis ce PC non concluant ($why) : beaucoup de box ne permettent pas ce test, faites un essai avec un ami." "Test from this PC inconclusive ($why): many routers do not allow this test, try with a friend.") }
        }
    } else { $lines = @((T "Adresse publique introuvable (pas d'accès Internet ?)." "Public address not found (no Internet access?).")) + $lines; $warn = $true }
    $lines += (T 'Au premier lancement, autorisez BEASTS.EXE dans le pare-feu Windows (réseaux privés et publics).' 'On first launch, allow BEASTS.EXE in the Windows firewall (private and public networks).')
    $lNet.Text = ($lines -join "`n"); $lNet.ForeColor = $(if ($warn) { [System.Drawing.Color]::DarkRed } else { [System.Drawing.Color]::DarkGreen })
    $form.Cursor = [System.Windows.Forms.Cursors]::Default
    $script:netDone = $true
    try { Add-Content -Path (Join-Path $here 'online_log.txt') -Value ("$(Get-Date -Format s)`r`n" + $u.Log + ($lines -join "`r`n") + "`r`n") } catch {}
}
$bNet.Add_Click({ try { Prepare-Net } catch { $form.Cursor = [System.Windows.Forms.Cursors]::Default; $lNet.Text = (T "Erreur : $($_.Exception.Message)" "Error: $($_.Exception.Message)") } })
$bCopy.Add_Click({ if ($script:addr) { [System.Windows.Forms.Clipboard]::SetText($script:addr); $bCopy.Text = (T 'Copiée !' 'Copied!') } })
$nPort.Add_ValueChanged({ $script:netDone = $false; $bCopy.Enabled = $false; $bCopy.Text = (T 'Copier l''adresse' 'Copy the address') })
& $updRows

$gJoin = New-Object Windows.Forms.GroupBox; $gJoin.Text = (T 'Invité' 'Guest'); $gJoin.SetBounds(16, 666, 528, 64); $form.Controls.Add($gJoin)
$lj = New-Object Windows.Forms.Label; $lj.Text = (T "Adresse (IP:port)" "Address (IP:port)"); $lj.SetBounds(12, 27, 150, 24); $gJoin.Controls.Add($lj)
$tHost = New-Object Windows.Forms.TextBox; $tHost.SetBounds(164, 24, 350, 26); $tHost.Text = $saved.host; $gJoin.Controls.Add($tHost)

$bGo = New-Object Windows.Forms.Button; $bGo.Text = (T 'Lancer' 'Start'); $bGo.SetBounds(616, 746, 90, 34); $form.Controls.Add($bGo); $form.AcceptButton = $bGo
$bNo = New-Object Windows.Forms.Button; $bNo.Text = (T 'Annuler' 'Cancel'); $bNo.SetBounds(710, 746, 90, 34); $bNo.DialogResult = 'Cancel'; $form.Controls.Add($bNo); $form.CancelButton = $bNo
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
            $port = [int]$nPort.Value
            if (-not $script:netDone) { Prepare-Net }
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
            if ($script:addr) { $script:info += (T "`n`nAdresse à donner à vos amis : $($script:addr)$(if ($script:mapped) { '' } else { '  (port non ouvert automatiquement : voir le lanceur)' })" "`n`nAddress to give to your friends: $($script:addr)$(if ($script:mapped) { '' } else { '  (port not opened automatically: see the launcher)' })") }
            $saved.map = $m.Fichier; $saved.mode = $mode; $saved.seats = "$($humans.Count)"; $saved.delay = "$($nDelay.Value)"; $saved.disease = $disVals[$cDis.SelectedIndex]; $saved.gold = $goldVals[$cGold.SelectedIndex]; $saved.tech = $techVals[$cTech.SelectedIndex]; $saved.fow = $(if ($chkFow.Checked) { '1' } else { '0' })
            $saved.port = "$port"; $saved.villages = $occ -join ','; $saved.teams = $teams -join ','; $saved.ai = "$($cAI.SelectedIndex)"
        } else {
            $h = $tHost.Text.Trim(); if (-not $h) { Msg (T "Indiquez l'adresse de l'hôte (par exemple 203.0.113.45:47621)." "Enter the host's address (for example 203.0.113.45:47621).") 'Warning'; return }
            $full = $h
            if ($h -match '^\[?([^\[\]]+?)\]?:(\d{2,5})$') { $h = $matches[1]; $port = [int]$matches[2] }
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
            $saved.host = $full
        }
        $saved.name = $name
        $saved.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content $cfgFile -Encoding UTF8
        $script:ok = $true; $form.Close()
    } catch {
        $form.Cursor = [System.Windows.Forms.Cursors]::Default
        $err = $_.Exception; while ($err.InnerException) { $err = $err.InnerException }
        Msg ((T "Impossible de préparer la partie :`n$($err.Message)`n`n" "Cannot prepare the game:`n$($err.Message)`n`n") +
             (T "Vérifiez que l'hôte a déjà lancé le jeu depuis « Partie en ligne », l'adresse saisie (IP:port), " "Check that the host has already started the game from 'Online Game', the address entered (IP:port), ") +
             (T "et que le port est ouvert chez lui (son lanceur l'indique)." "and that the port is open on their side (their launcher shows it).")) 'Error'
    }
})
[void]$form.ShowDialog()
if ($script:BBRestart) { Restart-BBLauncher }
if (-not $script:ok) { Restore-Slot; if (Test-Path $session) { Remove-Item $session -Force }; if ($script:mapped -and $script:up) { try { $script:up.Close($script:mapped) } catch {} }; exit 0 }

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
    if ($script:mapped -and $script:up) { try { $script:up.Close($script:mapped) } catch {} }
}
