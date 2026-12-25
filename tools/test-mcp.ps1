# Talks to the program the way an AI assistant does, about a real folder that
# this script creates itself, and checks that nothing in it changes. On a build
# machine it also looks for the proposal in the window.
param([Parameter(Mandatory)][string]$Exe, [string]$Folder = "$env:SystemDrive\dilim-mcp-test")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/ui.ps1"
if (Test-Path $Folder) { throw "$Folder already exists." }
New-Item -ItemType Directory "$Folder\files", "$Folder\settings" | Out-Null
foreach ($n in 'old backup.zip', 'çalışma.txt') { [IO.File]::WriteAllBytes("$Folder\files\$n", [byte[]]::new(3MB)) }
"language=0" | Set-Content "$Folder\settings\settings.txt"
$env:DILIM_DATA = "$Folder\settings"
function Get-State { Get-ChildItem -Recurse "$Folder\files" | ForEach-Object { "$($_.FullName) $($_.LastWriteTimeUtc.Ticks) $((Get-FileHash $_.FullName).Hash)" } }
$before = Get-State

$start = [Diagnostics.ProcessStartInfo]::new((Resolve-Path $Exe).Path, '--mcp')
$start.UseShellExecute = $false
$start.RedirectStandardInput = $start.RedirectStandardOutput = $true
$start.StandardOutputEncoding = [Text.Encoding]::UTF8
$server = [Diagnostics.Process]::Start($start)
$own = $null
$meta = @{ 'io.modelcontextprotocol/protocolVersion' = '2026-07-28'; 'io.modelcontextprotocol/clientCapabilities' = @{} }
function Send-Request($Method, $Params = @{}) {
    $line = @{ jsonrpc = '2.0'; id = 1; method = $Method; params = $Params + @{ _meta = $meta } } | ConvertTo-Json -Compress -Depth 9
    $bytes = [Text.Encoding]::UTF8.GetBytes("$line`n")
    $server.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
    $server.StandardInput.BaseStream.Flush()
    $server.StandardOutput.ReadLine() | ConvertFrom-Json
}
function Use-Tool($Name, $Arguments = @{}) {
    $r = (Send-Request 'tools/call' @{ name = $Name; arguments = $Arguments }).result
    if ($r.isError) { throw "$Name : $($r.content[0].text)" }
    $r.content[0].text | ConvertFrom-Json
}
try {
    Assert 'the server introduces itself' ((Send-Request 'server/discover').result.supportedVersions -contains '2026-07-28')
    $tools = (Send-Request 'tools/list').result.tools
    Assert 'one tool writes, and only its list' (@($tools | Where-Object { -not $_.annotations.readOnlyHint }).name -eq 'suggest_cleanup')
    Assert 'there is no tool to delete with' ((Send-Request 'tools/call' @{ name = 'delete_file'; arguments = @{ path = "$Folder\files" } }).error.code -eq -32602)
    Assert 'the folder is measured' ((Use-Tool 'scan_disk' @{ path = "$Folder\files" }).files -eq 2)
    Assert 'names arrive intact' ((Use-Tool 'list_folder' @{ path = "$Folder\files" }).entries.name -contains 'çalışma.txt')
    $r = Use-Tool 'suggest_cleanup' @{ items = @(@{ path = "$Folder\files\old backup.zip"; reason = 'A backup from years ago.' }, @{ path = "$env:SystemRoot"; reason = 'x' }) }
    Assert 'the backup is put on the list' (@($r.listed).Count -eq 1)
    Assert 'Windows is not' (@($r.refused).Count -eq 1)
    Assert 'nothing changed on the disk' (-not (Compare-Object $before (Get-State)))
    $server.StandardInput.Close()
    Assert 'the server ends with the assistant' ($server.WaitForExit(3000) -and $server.ExitCode -eq 0)

    if ($env:CI) {
        $own = Start-Process $Exe -ArgumentList '--scan', "$Folder\files" -PassThru
        Open-Window $own.Id
        Open-Page 'Cleanup'
        Push-Button 'Suggested by AI*'
        $box = Get-Control CheckBox 'old backup.zip'
        Assert 'the window shows it, not ticked' ((Get-Pattern $box Toggle).Current.ToggleState -eq 'Off')
        Assert 'with the reason' (Get-Control Text '*A backup from years ago.*')
        Push-Button 'Clear list'
        Assert 'the list can be cleared' (Wait-For { -not (Test-Path "$Folder\settings\ai-suggestions.json") } 'an empty list')
        Assert 'clearing it deletes no file' (-not (Compare-Object $before (Get-State)))
    }
} finally {
    foreach ($p in $server, $own) { if ($p -and -not $p.HasExited) { Stop-Process $p; $p.WaitForExit() } }
    Remove-Item -Recurse -Force $Folder
}
