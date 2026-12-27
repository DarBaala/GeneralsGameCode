# Called by build.cmd.
# release_files.ps1 plan  <version> <out folder> <textures .big> [folder of Contra]
#   Writes released-files.txt: size, SHA-256 and place of every big file of this release. Compares it with
#   NMTEG\installer\released-files.txt, the list of the last PUBLISHED release, and writes the names of the unchanged files to
#   needed.txt ("|name|name|") for the light setup. No list, or nothing unchanged: no needed.txt, so only the full setup is made.
# release_files.ps1 write <version> <out folder>
#   Writes update.txt for the setups in the out folder. The game reads it from the newest release on GitHub.
param([string]$Mode, [string]$Version, [string]$Out, [string]$Textures, [string]$Contra)
$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$list = Join-Path $Out 'released-files.txt'
$needed = Join-Path $Out 'needed.txt'
function Get-Sum([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLower() }
function Read-List([string]$Path) {
    $result = @{ version = $null; files = @() }
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^version (\d+\.\d+\.\d+)$') { $result.version = [version]$Matches[1] }
        elseif ($line -match '^\d+ [0-9a-f]{64} \S.*$') { $result.files += $line }
        elseif ($line -ne '' -and $line[0] -ne '#') { throw "$Path, wrong line: $line" }
    }
    if ($null -eq $result.version) { throw "$Path has no version" }
    $result
}

if ($Mode -eq 'plan') {
    New-Item -ItemType Directory -Force $Out | Out-Null
    foreach ($old in $list, $needed) { if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old } }
    $big = @(@{ source = $Textures; path = '!ZH_HD_Textures.big' })
    if ($Contra) { foreach ($file in Get-ChildItem -LiteralPath $Contra -Filter *.ctr | Sort-Object Name) { $big += @{ source = $file.FullName; path = "NMTEG64\Contra\$($file.Name)" } } }
    $lines = @($big | ForEach-Object { "$((Get-Item -LiteralPath $_.source).Length) $(Get-Sum $_.source) $($_.path)" })
    [IO.File]::WriteAllText($list, "# The big files of a release. After publishing it, copy this file to NMTEG\installer and commit it: the next light setup leaves out what is unchanged.`nversion $Version`n$($lines -join "`n")`n", $utf8)
    $lastFile = Join-Path $PSScriptRoot 'released-files.txt'
    if (-not (Test-Path -LiteralPath $lastFile)) { 'No list of a published release: only the full setup.'; exit 0 }
    $last = Read-List $lastFile
    if ($last.version -ge [version]$Version) { "The last published release is $($last.version), not older than this one: only the full setup."; exit 0 }
    $same = @($lines | Where-Object { $last.files -contains $_ })
    if ($same.Count -eq 0) { "All big files changed since $($last.version): only the full setup."; exit 0 }
    [IO.File]::WriteAllText($needed, '|' + (($same | ForEach-Object { Split-Path -Leaf ($_ -split ' ', 3)[2] }) -join '|') + '|', $utf8)
    "Light setup against $($last.version), left out: $([IO.File]::ReadAllText($needed))"
}
elseif ($Mode -eq 'write') {
    $full = Get-Item -LiteralPath (Join-Path $Out "NMTEG-ZH64-Setup-$Version.exe")
    if ($full.Length -gt 2047MB) { throw "The full setup is over 2047 MB, GitHub does not take it" }
    if ($full.Length -gt 1024MB) { Write-Warning 'The full setup is over 1024 MB: games of version 2.7.0 to 2.8.1 cannot load it' }
    $text = "NMTEG-UPDATE 1`nversion $Version`nsize $($full.Length)`nsha256 $(Get-Sum $full.FullName)`n"
    $lightPath = Join-Path $Out "NMTEG-ZH64-Update-$Version.exe"
    if (Test-Path -LiteralPath $needed) {
        $light = Get-Item -LiteralPath $lightPath
        $names = [IO.File]::ReadAllText($needed)
        $text += "light-size $($light.Length)`nlight-sha256 $(Get-Sum $light.FullName)`n"
        foreach ($line in (Read-List $list).files) { if ($names.Contains("|$(Split-Path -Leaf ($line -split ' ', 3)[2])|")) { $text += "need $line`n" } }
    }
    if ($text.Length -ge 2047) { throw 'update.txt must stay below 2047 bytes: games of version 2.7.0 to 2.8.1 read no more' }
    [IO.File]::WriteAllText((Join-Path $Out 'update.txt'), $text, $utf8)
    'To publish: ' + ((Get-ChildItem -LiteralPath $Out -File | Where-Object { $_.Name -like "NMTEG-ZH64-*-$Version.exe" -or $_.Name -eq 'update.txt' } | ForEach-Object { "$($_.Name) ($([math]::Round($_.Length / 1MB, 1)) MB)" }) -join ', ')
}
else { throw 'plan or write' }
