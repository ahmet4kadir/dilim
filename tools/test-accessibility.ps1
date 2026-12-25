# Uses the program the way a screen reader does: finds controls by name and
# role, presses them and checks what changed. Works on the invented demo data.
param([string]$Exe, [int]$ProcessId)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/ui.ps1"
$own = $null
if (-not $ProcessId) { $own = Start-Process $Exe -ArgumentList '--demo' -PassThru; $ProcessId = $own.Id }
try {
    Open-Window $ProcessId
    $disk = Get-Control CheckBox 'C:*System'
    Assert 'a disk is ticked' ((Get-Pattern $disk Toggle).Current.ToggleState -eq 'On')
    (Get-Pattern $disk Toggle).Toggle()
    Start-Sleep -Milliseconds 300
    Assert 'the disk can be unticked' ((Get-Pattern $disk Toggle).Current.ToggleState -eq 'Off')

    Open-Page 'Files'
    (Get-Pattern (Get-Control Edit '*') Value).SetValue('windows-test')
    Assert 'the search shows the file in its folder' ((Get-Control Button 'windows-test.vhdx*47.0 GB*') -and (Get-Control Button 'Virtual machines*'))
    (Get-Pattern (Get-Control RadioButton 'List') SelectionItem).Select()
    Assert 'the list shows only the file' (Wait-For { (Find-Control Button 'windows-test.vhdx*47.0 GB*') -and -not (Find-Control Button 'Virtual machines*') } 'the list')
    (Get-Pattern (Get-Control RadioButton 'Folders') SelectionItem).Select()

    Open-Page 'Memory'
    Push-Button 'Close'
    Assert 'the dialog opens' (Get-Control Text 'Close Starfall Odyssey?')
    Assert 'what is behind the dialog is hidden' (-not (Find-Control TabItem '*'))
    Push-Button 'Cancel'
    Assert 'the page comes back, announced as selected' ((Get-Pattern (Get-Control TabItem 'Memory') SelectionItem).Current.IsSelected)
    Assert 'plain text is readable' (Get-Control Text '*in use')

    Open-Page 'Startup'
    $before = (Get-Control Text '*programs start with Windows*').Current.Name
    Push-Button 'Turn off'
    Assert 'a startup program can be turned off' (Wait-For { (Get-Control Text '*programs start with Windows*').Current.Name -ne $before } 'a changed summary')

    Open-Page 'Cleanup'
    Push-Button 'Unused large files*'
    (Get-Pattern (Get-Control CheckBox 'laptop-2022.zip') Toggle).Toggle()
    Push-Button 'Move to another disk*'
    Assert 'a target without enough room is refused' ((Get-Control Text 'Not enough*') -and -not (Get-Control Button 'Move').Current.IsEnabled)
    Push-Button 'Cancel'
    (Get-Pattern (Get-Control CheckBox 'laptop-2022.zip') Toggle).Toggle()
    (Get-Pattern (Get-Control CheckBox 'phone-backup.zip') Toggle).Toggle()
    Push-Button 'Move to another disk*'
    Assert 'the move dialog names file and target' (Get-Control Text '*:\*phone-backup.zip')
    Push-Button 'Move'
    Assert 'the result of the move is shown' (Get-Control Text '1 items moved to the other disk*')
    Push-Button 'Close'
    Assert 'the moved file is no longer suggested' (Wait-For { (Find-Control TabItem 'Cleanup') -and -not (Find-Control CheckBox 'phone-backup.zip') } 'the list without the file')

    Push-Button 'Suggested by AI*'
    Assert 'proposals of an assistant are never ticked' ((Get-Pattern (Get-Control CheckBox 'Screen recordings') Toggle).Current.ToggleState -eq 'Off')
    Push-Button 'Clear list'
    Assert 'the proposals can be cleared' (Wait-For { -not (Find-Control CheckBox 'Screen recordings') } 'an empty list')
} finally {
    if ($own) { Stop-Process $own }
}
