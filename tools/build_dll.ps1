$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ZigExe = (Get-ChildItem "$Root\toolchain" -Recurse -Filter "zig.exe" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
if (-not $ZigExe) {
    $cmd = Get-Command zig -ErrorAction SilentlyContinue
    if ($cmd) { $ZigExe = $cmd.Source }
}
if (-not $ZigExe) {
    throw "zig.exe not found under $Root\toolchain or on PATH"
}
Write-Host "Using Zig: $ZigExe"

$ObjDir = Join-Path $Root "build"
$DistDir = Join-Path $Root "dist"
New-Item -ItemType Directory -Force $ObjDir | Out-Null
New-Item -ItemType Directory -Force $DistDir | Out-Null

$MhSrc = Join-Path $Root "refs\minhook\src"
$MhInc = Join-Path $Root "refs\minhook\include"
if (-not (Test-Path $MhSrc)) {
    throw "MinHook sources not found at $MhSrc. Clone https://github.com/TsudaKageyu/minhook into refs/minhook first."
}

$PrefixMap = "-ffile-prefix-map=$Root=."

$CFiles = @(
    "$MhSrc\buffer.c",
    "$MhSrc\hook.c",
    "$MhSrc\trampoline.c",
    "$MhSrc\hde\hde64.c"
)

$Objs = @()
foreach ($cf in $CFiles) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($cf)
    $obj = "$ObjDir\$name.o"
    & $ZigExe cc -target x86_64-windows-gnu -O2 -DNDEBUG "$PrefixMap" -I"$MhInc" -c "$cf" -o "$obj"
    if ($LASTEXITCODE -ne 0) { throw "Failed compiling $cf" }
    $Objs += $obj
}

$DllObj = "$ObjDir\dllmain.o"
& $ZigExe c++ -target x86_64-windows-gnu -std=c++20 -O2 -DNDEBUG "$PrefixMap" -Wall -Wextra -Wno-unused-parameter -I"$MhInc" -I"$Root\src" -c "$Root\src\dllmain.cpp" -o "$DllObj"
if ($LASTEXITCODE -ne 0) { throw "Failed compiling dllmain.cpp" }
$Objs += $DllObj

$OutDll = Join-Path $DistDir "nr_discovery_overhaul.dll"
& $ZigExe c++ -target x86_64-windows-gnu -shared -static -O2 -s -o "$OutDll" @Objs -lkernel32 -luser32 -lgdi32 -luuid "-Wl,--gc-sections" "-Wl,--strip-all"
if ($LASTEXITCODE -ne 0) { throw "Failed linking $OutDll" }

Remove-Item (Join-Path $DistDir "nr_discovery_overhaul.pdb") -ErrorAction SilentlyContinue
Write-Host "Built successfully: $OutDll"
Get-Item $OutDll | Select-Object Name, Length, LastWriteTime
