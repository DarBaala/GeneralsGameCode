# update_txt.ps1 <setup.exe> <version>: writes update.txt beside the setup. The game reads it from the newest GitHub release.
param([string]$Setup, [string]$Version)
$ErrorActionPreference = 'Stop'
$item = Get-Item -LiteralPath $Setup
$sum = (Get-FileHash -LiteralPath $Setup -Algorithm SHA256).Hash.ToLower()
$text = "NMTEG-UPDATE 1`nversion $Version`nsize $($item.Length)`nsha256 $sum`n"
[IO.File]::WriteAllText((Join-Path $item.DirectoryName 'update.txt'), $text)
