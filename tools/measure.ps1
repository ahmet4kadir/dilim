# Measures what an open but idle window costs. Uses the demo data.
param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference = 'Stop'
'Program size: {0:N0} KB' -f ((Get-Item $Exe).Length / 1KB)
$p = Start-Process $Exe -ArgumentList '--demo' -PassThru
try {
    Start-Sleep 4
    $p.Refresh()
    $before = $p.TotalProcessorTime
    Start-Sleep 10
    $p.Refresh()
    'Idle: {0:N1} MB private, {1:N1} MB working set, {2:N0} ms CPU in 10 s' -f ($p.PrivateMemorySize64 / 1MB), ($p.WorkingSet64 / 1MB),
        ($p.TotalProcessorTime - $before).TotalMilliseconds
} finally {
    Stop-Process $p
}
