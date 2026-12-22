# Builds VertixWardrobe.asi (Release, x64) with the Visual Studio 2022 Build Tools and stages
# an install folder in dist\. Run tools\fetch-sdk.ps1 once first.
param([ValidateSet('Release', 'Debug')][string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not (Test-Path "$root\third_party\vicehook-sdk\lib\ViceHook.lib")) {
    & "$root\tools\fetch-sdk.ps1"
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio 2022 (or Build Tools) with the C++ x64 tools was not found.' }
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) { $cmake = 'cmake' }

& $cmake -S $root -B "$root\build" -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE) { throw 'CMake configure failed' }
& $cmake --build "$root\build" --config $Config --parallel
if ($LASTEXITCODE) { throw 'Build failed' }

# Stage dist\mods\ exactly as it goes beside vodka.exe
$dist = "$root\dist\mods"
if (Test-Path "$root\dist") { Remove-Item -Recurse -Force "$root\dist" }
New-Item -ItemType Directory -Force "$dist\VertixWardrobe" | Out-Null
Copy-Item "$root\build\$Config\VertixWardrobe.asi" $dist
Copy-Item "$root\package\VertixWardrobe.manifest.ini" $dist
Copy-Item "$root\package\VertixWardrobe.ini" "$dist\VertixWardrobe\"
Copy-Item "$root\docs\INSTALL.md", "$root\THIRD-PARTY.md" "$root\dist\"
Write-Host "Built: $dist\VertixWardrobe.asi"
