# Creates a small NTFS volume inside a file and fills it with the cases that
# are easy to get wrong. Needs administrator rights; used by CI.
param([Parameter(Mandatory)][ValidatePattern('^[A-Z]$')][string]$Letter)
$ErrorActionPreference = 'Stop'
if (Test-Path "${Letter}:\") { throw "Drive ${Letter}: is already in use." }

$disk = Join-Path ([IO.Path]::GetTempPath()) "dilim-test-$PID.vhdx"
@"
create vdisk file="$disk" maximum=400 type=expandable
select vdisk file="$disk"
attach vdisk
create partition primary
format fs=ntfs quick label=DilimTest
assign letter=$Letter
"@ | diskpart
if ($LASTEXITCODE) { throw 'diskpart failed' }

$root = "${Letter}:\"
$random = [Random]::new(42)
foreach ($d in 1..12) {
    $dir = New-Item -ItemType Directory "${root}folder $d\nested\deeper"
    foreach ($f in 1..25) {
        $bytes = [byte[]]::new($random.Next(1, 200000))
        $random.NextBytes($bytes)
        [IO.File]::WriteAllBytes("$($dir.FullName)\file $f.bin", $bytes)
    }
    [IO.File]::WriteAllText("$($dir.Parent.FullName)\tiny.txt", 'fits into the file record')
}
# Unicode, a long name, hard links, a junction, compression, deletions
[IO.File]::WriteAllText("${root}$([char]0x015F)ark$([char]0x0131) $([char]0xD83D)$([char]0xDE00).txt", 'x' * 5000)
[IO.File]::WriteAllText("${root}$('n' * 240).txt", 'x' * 5000)
foreach ($i in 1..12) { New-Item -ItemType HardLink "${root}link $i.bin" -Target "${root}folder 1\nested\deeper\file 1.bin" | Out-Null }
New-Item -ItemType Junction "${root}junction" -Target "${root}folder 2" | Out-Null
[IO.File]::WriteAllText("${root}compressed.txt", 'compress me ' * 200000)
compact /c "${root}compressed.txt" | Out-Null
Remove-Item -Recurse "${root}folder 12"
Write-VolumeCache $Letter
Get-Volume $Letter | Format-Table DriveLetter, FileSystem, Size, SizeRemaining
