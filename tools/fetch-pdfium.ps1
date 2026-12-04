# Downloads the pinned prebuilt PDFium (bblanchon/pdfium-binaries) into native/third_party/pdfium,
# checking its SHA-256. Run from the repo root:  powershell -ExecutionPolicy Bypass -File tools/fetch-pdfium.ps1
# To move to a newer release, change $tag and $sha256 together.
$ErrorActionPreference = 'Stop'
$tag = 'chromium/8193'
$sha256 = '7af887b8d1644395b5b2f536c67e58c8901e6cd5d3ae78b6d1aa94e6cb92017f'

$root = Split-Path $PSScriptRoot -Parent
$third = Join-Path $root 'native\third_party'
$dest = Join-Path $third 'pdfium'
$archive = Join-Path $third 'pdfium-win-x64.tgz'
New-Item -ItemType Directory -Force $third | Out-Null

[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$ProgressPreference = 'SilentlyContinue'
Invoke-WebRequest "https://github.com/bblanchon/pdfium-binaries/releases/download/$tag/pdfium-win-x64.tgz" -OutFile $archive -UseBasicParsing
$actual = (Get-FileHash $archive -Algorithm SHA256).Hash.ToLower()
if ($actual -ne $sha256) { Remove-Item $archive; throw "PDFium checksum mismatch: $actual" }

if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force $dest | Out-Null
& "$env:SystemRoot\System32\tar.exe" -xzf $archive -C $dest
if ($LASTEXITCODE -ne 0) { throw 'could not extract PDFium' }
Remove-Item $archive
Write-Output "PDFium $tag ready in native/third_party/pdfium"
