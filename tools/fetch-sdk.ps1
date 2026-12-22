# Downloads the ViceHook release this plugin builds against, checks its SHA-256 against the value
# published on the release page, and copies only its SDK folder (headers, ViceHook.lib, simulator)
# into third_party\vicehook-sdk. Nothing from the zip is run.
param(
    [string]$Version = '0.29.2',
    [string]$Sha256  = 'b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root 'third_party\vicehook-sdk'
$work = Join-Path ([IO.Path]::GetTempPath()) ("vicehook-sdk-" + [guid]::NewGuid())
New-Item -ItemType Directory -Force $work | Out-Null
try {
    $zip = Join-Path $work "ViceHook-$Version-windows-x64.zip"
    $url = "https://github.com/0x000NULL/vicehook/releases/download/v$Version/ViceHook-$Version-windows-x64.zip"
    Write-Host "Downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
    $got = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($got -ne $Sha256) { throw "SHA-256 mismatch: expected $Sha256, got $got. Not using this file." }
    Write-Host "SHA-256 OK ($got)"
    Expand-Archive -Path $zip -DestinationPath (Join-Path $work 'x')
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Force $dest | Out-Null
    Copy-Item -Recurse (Join-Path $work 'x\SDK\*') $dest
    Copy-Item (Join-Path $work 'x\LICENSE') (Join-Path $dest 'LICENSE-ViceHook')
    Copy-Item (Join-Path $work 'x\templates\cpp\SDK\LICENSE-nativedb') (Join-Path $dest 'LICENSE-nativedb')
    Set-Content -Path (Join-Path $dest 'VERSION') -Value "$Version $Sha256"
    Write-Host "ViceHook $Version SDK is in $dest"
} finally {
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}
