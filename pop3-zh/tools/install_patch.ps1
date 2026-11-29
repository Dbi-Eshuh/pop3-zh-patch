param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [switch]$Restore,
    [ValidateRange(-1,1)][int]$Borderless = -1,
    [ValidateRange(0.5,8)][double]$DialogueSize,
    [ValidateRange(0,90)][double]$DialogueBottom,
    [ValidateRange(0.5,8)][double]$MovieSize,
    [ValidateRange(0,90)][double]$MovieBottom
)
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
$ErrorActionPreference = 'Stop'
trap { Write-Output $_.Exception.Message; exit 1 }
function Get-Sha256([string]$Path) {
    $stream = [System.IO.File]::OpenRead($Path)
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
    finally { $stream.Dispose(); $algorithm.Dispose() }
}
$gameRoot = (Resolve-Path -LiteralPath $GameDir).Path
$backup = Join-Path $gameRoot 'pop3zh\patch-backup'
$statePath = Join-Path $backup 'state.json'
$oldRoot = $null
# Identify an earlier package by its installation record, without embedding its name.
if (-not (Test-Path -LiteralPath $statePath)) {
    foreach ($directory in Get-ChildItem -LiteralPath $gameRoot -Directory) {
        $candidate = Join-Path $directory.FullName 'patch-backup\state.json'
        if ($directory.Name -eq 'pop3zh' -or -not (Test-Path -LiteralPath $candidate)) { continue }
        $record = @(Get-Content -LiteralPath $candidate -Raw -Encoding UTF8 | ConvertFrom-Json)
        if ('d3d9.dll' -in $record.path -and
            ($record.path -like 'Menu/ENGLISH/*') -and
            ($directory.Name + '/overlay.ini') -in $record.path) {
            if ($oldRoot) { throw '发现多份旧版安装记录，请先用对应旧版安装器还原。' }
            $oldRoot = $directory.FullName
            $backup = Split-Path $candidate
            $statePath = $candidate
        }
    }
}
$running = Get-Process POP3,PrinceOfPersia -ErrorAction SilentlyContinue | Where-Object {
    $_.Path -and (Split-Path $_.Path) -eq $gameRoot
}
if ($running) { throw '请先关闭波斯王子游戏及启动器，再安装或还原补丁。' }

if ($Restore) {
    if (-not (Test-Path -LiteralPath $statePath)) { throw '此目录没有安装备份，无需还原。' }
    $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    foreach ($entry in $state) {
        $target = Join-Path $gameRoot $entry.path
        if ($entry.existed) {
            New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
            Copy-Item -LiteralPath (Join-Path $backup $entry.path) -Destination $target -Force
        } elseif (Test-Path -LiteralPath $target) {
            # This branch runs only when the user explicitly invokes -Restore.
            Remove-Item -LiteralPath $target
        }
    }
    Write-Output '还原完成。已恢复安装前的文件，备份继续保留。'
    exit 0
}

$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'manifest.json') -Raw | ConvertFrom-Json
$state = @()
if (Test-Path -LiteralPath $statePath) { $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json }
$exePath = Join-Path $gameRoot 'POP3.EXE'
if (-not (Test-Path -LiteralPath $exePath -PathType Leaf)) { throw '所选目录中未找到 POP3.EXE。' }
$exeHash = Get-Sha256 $exePath
$compatNotice = $false
if ($exeHash -ne $manifest.exe_sha256) {
    $compatNotice = $true
}

# Check the entire package and original UI resources before writing any files.
foreach ($entry in $manifest.files) {
    $src = Join-Path (Join-Path $PSScriptRoot 'payload') $entry.path
    if ((Get-Sha256 $src) -ne $entry.sha256) {
        throw "补丁文件不完整，请重新解压：$($entry.path)"
    }
    if ($entry.original_sha256) {
        $targetFile = Join-Path $gameRoot $entry.path
        if (-not (Test-Path -LiteralPath $targetFile -PathType Leaf)) {
            if ($entry.path -in @('Menu/ENGLISH/P3Main.mgb', 'Menu/ENGLISH/P3InGame.mgb', 'Menu/ENGLISH/Fonts/POP3_24.mft', 'Menu/ENGLISH/Fonts/POP3_54.mft')) {
                throw "所选游戏目录缺少核心界面或字库文件：$($entry.path)"
            }
            $compatNotice = $true
            continue
        }
        $targetHash = Get-Sha256 $targetFile
        $previous = $state | Where-Object { $_.path -eq $entry.path } | Select-Object -First 1
        $knownInstalled = $previous -and $previous.PSObject.Properties['installed_sha256'] -and
                          $targetHash -eq $previous.installed_sha256
        if ($targetHash -ne $entry.original_sha256 -and
            -not $knownInstalled -and
            -not ($targetHash -eq $entry.sha256 -and (Test-Path -LiteralPath $statePath))) {
            $firstBytes = [System.IO.File]::ReadAllBytes($targetFile)
            if ($entry.path -like '*.mft' -and ($firstBytes.Length -lt 11 -or [System.Text.Encoding]::ASCII.GetString($firstBytes, 0, 10) -ne 'Magma Font')) {
                throw "游戏字库文件格式无效：$($entry.path)"
            }
            if ($entry.path -like '*.mgb' -and $firstBytes.Length -lt 64) {
                throw "游戏界面文件损坏或无效：$($entry.path)"
            }
            $compatNotice = $true
        }
    }
}

$oldSettings = $null
if ($oldRoot) {
    $oldSettingsPath = Join-Path $oldRoot 'overlay.ini'
    if (Test-Path -LiteralPath $oldSettingsPath) {
        $oldSettings = @(Get-Content -LiteralPath $oldSettingsPath -Encoding UTF8)
    }
    $newBackup = Join-Path $gameRoot 'pop3zh\patch-backup'
    New-Item -ItemType Directory -Force -Path (Split-Path $newBackup) | Out-Null
    # Both directories are direct children of the selected game root; preserve
    # original records and bytes so restore still reproduces the first install.
    Move-Item -LiteralPath $backup -Destination $newBackup
    $backup = $newBackup
    $statePath = Join-Path $backup 'state.json'
}

foreach ($entry in $manifest.files) {
    if (-not ($state | Where-Object { $_.path -eq $entry.path })) {
        $target = Join-Path $gameRoot $entry.path
        $existed = Test-Path -LiteralPath $target
        if ($existed) {
            $saved = Join-Path $backup $entry.path
            New-Item -ItemType Directory -Force -Path (Split-Path $saved) | Out-Null
            Copy-Item -LiteralPath $target -Destination $saved
        }
        $state += [pscustomobject]@{path=$entry.path; existed=$existed}
    }
}
New-Item -ItemType Directory -Force -Path $backup | Out-Null
$state | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $statePath -Encoding UTF8

foreach ($entry in $manifest.files) {
    $target = Join-Path $gameRoot $entry.path
    # Keep supported preferences, remove retired experiment/window-size keys.
    if ($entry.path -eq 'pop3zh/overlay.ini') {
        $configSource = if (Test-Path -LiteralPath $target) { $target } else {
            Join-Path (Join-Path $PSScriptRoot 'payload') $entry.path
        }
        $sourceLines = if ($null -ne $oldSettings) { $oldSettings } else {
            @(Get-Content -LiteralPath $configSource -Encoding UTF8)
        }
        $settings = @($sourceLines | Where-Object {
            $_ -notmatch '^\s*(box_alpha|win_w|win_h|hook_mode|demo|probe|draw_in_endscene|log_frames|dump_textures|max_dumps|hunt_font|trace_files|hunt_mem|trace_tex|hunt_pages|backread|atlas_paint)\s*='
        })
        if ($oldRoot) {
            $settings = @($settings | Where-Object { $_ -match '^\s*\w+\s*=' } | ForEach-Object {
                $_ -replace '^\s*atlas\s*=.*$', 'atlas=pop3zh\font-atlas.bin' `
                   -replace '^\s*subtitles\s*=.*$', 'subtitles=pop3zh\subtitles.txt'
            })
        }
        if ($Borderless -ge 0) {
            if ($settings -match '^\s*force_windowed\s*=') {
                $settings = @($settings -replace '^\s*force_windowed\s*=.*$', "force_windowed=$Borderless")
            } else { $settings += "force_windowed=$Borderless" }
        }
        # One-time migration to screen-relative sizes. Old pixel values are
        # retired, so upgrades also receive the requested 50% default size.
        if (-not ($settings -match '^\s*dialogue_bottom\s*=')) {
            $settings = @($settings -replace '^\s*bottom\s*=', 'dialogue_bottom=')
        }
        $settings = @($settings | Where-Object { $_ -notmatch '^\s*(zh_px|en_px|movie_px|bottom)\s*=' })
        $keys = @('dialogue_height', 'dialogue_bottom', 'movie_height', 'movie_bottom')
        $parameters = @('DialogueSize', 'DialogueBottom', 'MovieSize', 'MovieBottom')
        $defaults = @(3.3, 3.0, 4.5, 3.0)
        for ($i = 0; $i -lt $keys.Count; $i++) {
            $key = $keys[$i]
            if ($PSBoundParameters.ContainsKey($parameters[$i]) -or -not ($settings -match "^\s*$key\s*=") -or ($key -eq 'movie_height' -and ($settings -match '^\s*movie_height\s*=\s*0(?:\.0+)?\s*$'))) {
                $value = if ($PSBoundParameters.ContainsKey($parameters[$i])) { $PSBoundParameters[$parameters[$i]] } else { $defaults[$i] }
                $settings = @($settings | Where-Object { $_ -notmatch "^\s*$key\s*=" })
                $settings += $key + '=' + ($value / 100).ToString('0.####', [Globalization.CultureInfo]::InvariantCulture)
            }
        }
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        $utf8 = New-Object System.Text.UTF8Encoding($false)
        [System.IO.File]::WriteAllText($target, ($settings -join "`n") + "`n", $utf8)
        continue
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath (Join-Path (Join-Path $PSScriptRoot 'payload') $entry.path) -Destination $target -Force
}
foreach ($entry in $state | Where-Object { $_.path -notin $manifest.files.path }) {
    $target = Join-Path $gameRoot $entry.path
    if (Test-Path -LiteralPath $target -PathType Leaf) { Remove-Item -LiteralPath $target }
}
$retiredRoots = @($state | Where-Object { $_.path -notin $manifest.files.path } |
    ForEach-Object { ($_.path -split '/')[0] } | Sort-Object -Unique)
foreach ($name in $retiredRoots) {
    $retiredRoot = Join-Path $gameRoot $name
    if ((Test-Path -LiteralPath $retiredRoot -PathType Container) -and
        -not (Get-ChildItem -LiteralPath $retiredRoot -Force)) { Remove-Item -LiteralPath $retiredRoot }
    $oldLog = Join-Path $gameRoot ($name + '-overlay.log')
    if (Test-Path -LiteralPath $oldLog) { Remove-Item -LiteralPath $oldLog }
}
foreach ($entry in $state) {
    $target = Join-Path $gameRoot $entry.path
    if (Test-Path -LiteralPath $target) {
        $entry | Add-Member -NotePropertyName installed_sha256 -NotePropertyValue (Get-Sha256 $target) -Force
    }
}
$state | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $statePath -Encoding UTF8
if ($compatNotice) {
    Write-Output '汉化完成（已启用跨版本动态特征码兼容模式，原版文件已完整备份）。可关闭此窗口并正常启动游戏。'
} else {
    Write-Output '汉化完成。可关闭此窗口，从原来的游戏入口正常启动。'
}
