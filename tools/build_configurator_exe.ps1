$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$CfgDir = Join-Path $Root "configurator"
$BuildDir = Join-Path $Root "build\pyinstaller"
$DistDir = Join-Path $Root "dist"

New-Item -ItemType Directory -Force $BuildDir | Out-Null

python -m PyInstaller `
    --onefile `
    --windowed `
    --noconfirm `
    --clean `
    --name "NR_Discovery_Configurator" `
    --distpath "$DistDir" `
    --workpath "$BuildDir\work" `
    --specpath "$BuildDir" `
    --paths "$CfgDir" `
    --add-data "$CfgDir\vanilla_catalog.json;." `
    "$CfgDir\nr_configurator.pyw"

if ($LASTEXITCODE -ne 0) {
    throw "PyInstaller build failed with exit code $LASTEXITCODE"
}

Get-Item (Join-Path $DistDir "NR_Discovery_Configurator.exe") | Select-Object Name, Length, LastWriteTime
