# Builds the native C++ app into native/build/ with the Visual Studio compiler.
# Run from the repo root:  powershell -ExecutionPolicy Bypass -File tools/build-native.ps1 [-Test] [-Installer]
#   -Test       also builds and runs the headless tests in native/tests
#   -Installer  also builds the setup program (needs NSIS: on PATH, or the copy Tauri downloaded)
param([switch]$Test, [switch]$Installer)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$native = Join-Path $root 'native'
$build = Join-Path $native 'build'
$obj = Join-Path $build 'obj'
$pdfium = Join-Path $native 'third_party\pdfium'
# the app's names, as src/name.h defines them
$names = @{}
Select-String -Path (Join-Path $native 'src\name.h') -Pattern '^#define (\w+) "([^"]*)"' | ForEach-Object {
    $names[$_.Matches[0].Groups[1].Value] = $_.Matches[0].Groups[2].Value
}
$exe = "$build\$($names.APP_EXE).exe"

if (-not (Test-Path (Join-Path $pdfium 'bin\pdfium.dll'))) { & (Join-Path $PSScriptRoot 'fetch-pdfium.ps1') }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -products * -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio with the C++ tools was not found' }
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] }
}

New-Item -ItemType Directory -Force $obj, (Join-Path $build 'licenses') | Out-Null
$compile = @('/nologo', '/std:c++20', '/O1', '/GL', '/MT', '/EHsc', '/W3', '/utf-8', '/MP', '/Gy',
             '/DUNICODE', '/D_UNICODE', '/DNOMINMAX', "/I$pdfium\include", "/I$native\src")
$libs = @("$pdfium\lib\pdfium.dll.lib", 'user32.lib', 'gdi32.lib', 'shell32.lib', 'shlwapi.lib', 'ole32.lib', 'oleaut32.lib',
          'advapi32.lib', 'comdlg32.lib', 'comctl32.lib', 'd2d1.lib', 'dwrite.lib', 'windowscodecs.lib', 'dwmapi.lib',
          'bcrypt.lib', 'winhttp.lib', 'uuid.lib', 'xaudio2.lib', 'dxguid.lib', 'delayimp.lib')
# pdfium.dll is only loaded once a document is opened
$link = @('/LTCG', '/OPT:REF', '/OPT:ICF', '/DELAYLOAD:pdfium.dll', '/DELAYLOAD:winhttp.dll')

& rc.exe /nologo /fo "$obj\app.res" "$native\res\app.rc"
if ($LASTEXITCODE) { throw 'resource compilation failed' }
$sources = Get-ChildItem "$native\src\*.cpp" | ForEach-Object FullName
& cl.exe @compile "/Fo$obj\\" "/Fe$exe" $sources "$obj\app.res" /link @link /SUBSYSTEM:WINDOWS @libs
if ($LASTEXITCODE) { throw 'build failed' }
Copy-Item "$pdfium\bin\pdfium.dll" $build -Force
Copy-Item "$pdfium\LICENSE" "$build\licenses\pdfium.txt" -Force
Copy-Item "$pdfium\licenses\*" "$build\licenses" -Recurse -Force
Copy-Item "$native\res\fonts\*-OFL.txt", "$native\res\fonts\*-LICENSE.txt" "$build\licenses" -Force
Copy-Item "$native\res\typewriter-credits.txt" "$build\licenses" -Force
# the paper and sounds sit beside the exe; the classic typewriter's pictures are downloaded (make_addon.py)
Copy-Item "$native\res\typewriter" $build -Recurse -Force

if ($Test) {
    $testObj = Join-Path $obj 'test'
    New-Item -ItemType Directory -Force $testObj | Out-Null
    $core = 'util', 'model', 'pdf', 'pdf_marks', 'outline' | ForEach-Object { "$native\src\$_.cpp" }
    & cl.exe @compile "/Fo$testObj\\" "/Fe$build\core_test.exe" "$native\tests\core_test.cpp" $core /link /LTCG /SUBSYSTEM:CONSOLE @libs
    if ($LASTEXITCODE) { throw 'test build failed' }
    & "$build\core_test.exe"
    if ($LASTEXITCODE) { throw 'tests failed' }
}

if ($Installer) {
    $nsis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
    if (-not $nsis) { $nsis = Get-ChildItem "$env:LOCALAPPDATA\tauri\NSIS*\makensis.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
    if (-not $nsis) { throw 'NSIS (makensis.exe) was not found' }
    $defines = $names.GetEnumerator() | ForEach-Object { "/D$($_.Key)=$($_.Value)" }
    & $nsis /V2 @defines "$native\installer.nsi"
    if ($LASTEXITCODE) { throw 'installer build failed' }
}

Get-ChildItem "$build\*.exe", "$build\*.dll" | Select-Object Name, Length
