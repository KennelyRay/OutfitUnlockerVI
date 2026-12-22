# Copies the game UI pictures VertixWardrobe's menu uses out of YOUR OWN game files, as PNG, into
# <mods>\VertixWardrobe\icons\. Read only on the game folder. Personal use: the pictures are the game's, so they are
# never put in dist\ or shared; run this on each PC.
#
# Why files: ViceHook's createTexture("game-picture:<name>") only finds a picture while a game screen that uses it is
# loaded (the pause menu, the character wheel), so the menu got "unavailable" for nearly all of them. A PNG file
# always loads.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\extract-icons.ps1 -Mods "<mods folder>" -Game "<game folder>"
# (one mods folder per run)
param(
    [Parameter(Mandatory)] [string[]] $Mods,
    [Parameter(Mandatory)] [string] $Game,   # the game folder: the one that holds data.rpf
    [string] $Vicerpf = (Join-Path $env:LOCALAPPDATA "ViceHook\vicerpf\vicerpf.exe")  # where ViceHook's install.bat puts it
)
$ErrorActionPreference = 'Stop'

# The texture dictionaries and the pictures taken from each (names as the game's files hold them)
$want = [ordered]@{
    'character_switch'   = @('switch_jason', 'switch_lucia')
    'pausemenu_textures' = @('index_retail', 'index_progress', 'index_settings', 'index_brief', 'lock',
                             'selection_arrow_left', 'selection_arrow_right')
    'blips'              = @('blip_store_clothes', 'blip_store_clothes_formal', 'blip_store_clothes_sports',
                             'blip_store_clothes_souvenir', 'blip_store_shoe', 'blip_store_barber', 'blip_store_tattoo',
                             'blip_store_jewelry', 'blip_collectible_watch', 'blip_ambient_makeup', 'blip_capacity_clothing',
                             'blip_ambient_wardrobe', 'blip_bag')
}

$tmp = Join-Path $env:TEMP ("vw-icons-" + [guid]::NewGuid())
New-Item -ItemType Directory $tmp | Out-Null
try {
    $found = @{}
    foreach ($dict in $want.Keys) {
        $entry = @(& $Vicerpf find $Game "*textures/ui/*/$dict.ztd" 2>&1 | Where-Object { $_ -like '*.ztd' })
        if ($entry.Count -ne 1) { throw "Found $($entry.Count) entries for $dict.ztd in $Game" }
        & $Vicerpf convert (Join-Path $Game $entry[0]) -o (Join-Path $tmp $dict) | Out-Null
        Get-ChildItem (Join-Path $tmp $dict) -Recurse -File -Filter *.png | ForEach-Object { $found[$_.BaseName] = $_.FullName }
    }
    $missing = @($want.Values | ForEach-Object { $_ } | Where-Object { -not $found.ContainsKey($_) })
    if ($missing) { Write-Warning ("Not in the game files: " + ($missing -join ', ')) }
    foreach ($m in $Mods) {
        $dst = Join-Path $m 'VertixWardrobe\icons'
        New-Item -ItemType Directory -Force $dst | Out-Null
        $n = 0
        foreach ($name in ($want.Values | ForEach-Object { $_ })) {
            if ($found.ContainsKey($name)) { Copy-Item $found[$name] (Join-Path $dst "$name.png") -Force; $n++ }
        }
        "$n pictures -> $dst"
    }
} finally {
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
