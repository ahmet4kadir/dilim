# Drives the real program, without demo data: saves a CSV file, excludes a file
# and moves one to another disk. It only touches files it creates itself. Opens
# menus and dialogs that take the keyboard, so it is meant for a build machine.
param([Parameter(Mandatory)][string]$Exe, [string]$Folder = "$env:SystemDrive\dilim-window-test")
$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw 'Only for a build machine.' }
. "$PSScriptRoot/ui.ps1"
if (Test-Path $Folder) { throw "$Folder already exists." }
New-Item -ItemType Directory "$Folder\files", "$Folder\settings" | Out-Null
$bytes = [byte[]]::new(3MB)
[Random]::new(1).NextBytes($bytes)
foreach ($n in 'alpha', 'beta', 'gamma') { [IO.File]::WriteAllBytes("$Folder\files\$n.bin", $bytes) }
$env:DILIM_DATA = "$Folder\settings"
"language=0" | Set-Content "$Folder\settings\settings.txt"
$own = Start-Process $Exe -ArgumentList '--scan', "$Folder\files" -PassThru
$moved = $null
try {
    Open-Window $own.Id
    Open-Page 'Files'
    [void](Get-Control Button 'alpha.bin*' 15)

    Push-Button 'Save as CSV*'
    Save-As "$Folder\files.csv"
    (Get-Control Text '3 rows saved to *files.csv').Current.Name
    Assert 'the file has the chosen name' (Test-Path "$Folder\files.csv")
    Push-Button 'Close'
    $rows = Import-Csv "$Folder\files.csv"
    Assert 'the CSV file holds the three files' ($rows.Count -eq 3)
    $rows | Select-Object -First 1 | Format-List | Out-String | ForEach-Object { $_.Trim() }

    Select-Menu (Get-Control Button 'beta.bin*') 'Never suggest this'
    Assert 'the exclusion is saved' (Wait-For { Select-String -Quiet -SimpleMatch 'beta.bin' "$Folder\settings\settings.txt" } 'the exclusion in the settings')
    Open-Page 'Settings'
    $list = Get-Control Text '*beta.bin'
    Assert 'the settings page lists it' $list
    Push-Button 'Remove'
    Assert 'the exclusion can be removed' (Wait-For { -not (Select-String -Quiet -SimpleMatch 'beta.bin' "$Folder\settings\settings.txt") } 'settings without the exclusion')

    $hash = (Get-FileHash "$Folder\files\gamma.bin").Hash
    Open-Page 'Files'
    Start-Sleep 1
    Select-Menu (Get-Control Button 'gamma.bin*') 'Move to another disk*'
    $source = "$Folder\files\gamma.bin"
    $moved = (Wait-For { $window.FindAll('Children', [Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.Name -like '?:\*gamma.bin' -and $_.Current.Name -ne $source } | Select-Object -First 1 } 'the target path').Current.Name
    "    $source -> $moved"
    if (Test-Path $moved) { throw "$moved already exists." }
    Push-Button 'Move'
    Assert 'the move is reported' (Get-Control Text '1 items moved to the other disk*' 30)
    Assert 'the file arrived with the same contents' ((Get-FileHash $moved).Hash -eq $hash)
    Assert 'the original is gone' (-not (Test-Path $source))
    Assert 'the other files were left alone' ((Get-ChildItem "$Folder\files").Count -eq 2)
} finally {
    Stop-Process $own
    $own.WaitForExit()
    Remove-Item -Recurse -Force $Folder
    if ($moved -and (Test-Path $moved)) { Remove-Item $moved }
}
