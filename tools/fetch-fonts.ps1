# Downloads the app's font, Literata (Open Font License), from a pinned commit of google/fonts into
# native/third_party/fonts, checking its SHA-256. Run from the repo root:
#   powershell -ExecutionPolicy Bypass -File tools/fetch-fonts.ps1
$ErrorActionPreference = 'Stop'
$commit = '97b86ff6f36da243cc5de16185f9e82eebec2970'
$fonts = @(
    @{ name = 'Literata.ttf';        from = 'literata/Literata%5Bopsz,wght%5D.ttf';                 sha256 = 'b41138c9373112f32abb589cc22e8674b06ed4048b0c513be922bdd26f274440' }
    @{ name = 'Literata-OFL.txt';    from = 'literata/OFL.txt';             sha256 = '8742963604cd89dc81437811a850018fc03b2bfad686d7422c8235967c87614e' }
)

$root = Split-Path $PSScriptRoot -Parent
$dest = Join-Path $root 'native\third_party\fonts'
New-Item -ItemType Directory -Force $dest | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$ProgressPreference = 'SilentlyContinue'
foreach ($f in $fonts) {
    $part = Join-Path $dest ($f.name + '.part')
    Invoke-WebRequest "https://raw.githubusercontent.com/google/fonts/$commit/ofl/$($f.from)" -OutFile $part -UseBasicParsing
    $actual = (Get-FileHash $part -Algorithm SHA256).Hash.ToLower()
    if ($actual -ne $f.sha256) { throw "$($f.name) checksum mismatch: $actual" }
    Move-Item $part (Join-Path $dest $f.name) -Force
}
Write-Output 'Literata ready in native/third_party/fonts'
