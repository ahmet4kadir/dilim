# Installs, starts and removes the program again. For a build machine: it also
# removes the settings of the installed program.
param([Parameter(Mandatory)][string]$Setup)
$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw 'Only for a build machine.' }
$app = "$env:LOCALAPPDATA\Programs\Dilim"
$link = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Dilim.lnk"
$settings = "$env:LOCALAPPDATA\Dilim"
if (Test-Path $app) { throw "$app already exists." }
function Assert($What, $Ok) { if (-not $Ok) { throw "Failed: $What" }; "ok  $What" }
'Setup size: {0:N0} KB' -f ((Get-Item $Setup).Length / 1KB)
$p = Start-Process $Setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER' -PassThru -Wait
Assert 'the installer succeeds' ($p.ExitCode -eq 0)
Assert 'the program is there' (Test-Path "$app\Dilim.exe")
Assert 'the Start menu entry is there' (Test-Path $link)
$run = Start-Process "$app\Dilim.exe" -ArgumentList '--demo' -PassThru
Start-Sleep 2
Assert 'the installed program runs' (-not $run.HasExited)
Stop-Process $run
$run.WaitForExit()
New-Item -ItemType Directory -Force $settings | Out-Null
'language=0' | Set-Content "$settings\settings.txt"
Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait
foreach ($try in 1..50) { if (-not (Test-Path $app)) { break }; Start-Sleep -Milliseconds 200 }  # finishes in a second process
Assert 'the program folder is gone' (-not (Test-Path $app))
Assert 'the Start menu entry is gone' (-not (Test-Path $link))
Assert 'settings and history stay' (Test-Path "$settings\settings.txt")
Remove-Item -Recurse $settings
