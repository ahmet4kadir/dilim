# Finds and uses controls the way a screen reader does. Dot-source this file.
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type -Namespace Dilim -Name Native -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
[DllImport("user32.dll", EntryPoint = "SendMessageW")] public static extern IntPtr Send(IntPtr h, uint m, IntPtr w, IntPtr l);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetMenuStringW(IntPtr m, uint i, System.Text.StringBuilder s, int n, uint f);
[DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr m, uint i, uint f);
[DllImport("user32.dll")] public static extern int GetMenuItemCount(IntPtr m);
[DllImport("user32.dll")] public static extern bool ScreenToClient(IntPtr h, ref System.Drawing.Point p);
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
'@ -ReferencedAssemblies System.Drawing
[void][Dilim.Native]::SetProcessDpiAwarenessContext([IntPtr]-4)
$A = [Windows.Automation.AutomationElement]

function Wait-For([scriptblock]$Look, [string]$What, [int]$Seconds = 6) {
    $end = (Get-Date).AddSeconds($Seconds)
    do {
        $found = & $Look
        if ($found) { return $found }
        Start-Sleep -Milliseconds 100
    } while ((Get-Date) -lt $end)
    throw "Not found: $What"
}
function Open-Window([int]$ProcessId) {
    $script:window = Wait-For { $A::RootElement.FindFirst('Children', [Windows.Automation.PropertyCondition]::new($A::ProcessIdProperty, $ProcessId)) } 'the window' 15
}
function Find-Control($Type, $Name) {
    foreach ($e in $window.FindAll('Children', [Windows.Automation.PropertyCondition]::new($A::ControlTypeProperty, [Windows.Automation.ControlType]::$Type))) {
        if ($e.Current.Name -like $Name) { return $e }
    }
}
function Get-Control($Type, $Name, [int]$Seconds = 6) { Wait-For { Find-Control $Type $Name } "$Type '$Name'" $Seconds }
function Get-Pattern($Element, $Name) { $Element.GetCurrentPattern(("Windows.Automation.${Name}Pattern" -as [type])::Pattern) }
function Open-Page($Name) { (Get-Pattern (Get-Control TabItem $Name) SelectionItem).Select() }
function Push-Button($Name) { (Get-Pattern (Get-Control Button $Name) Invoke).Invoke() }
function Assert($What, $Ok) { if (-not $Ok) { throw "Failed: $What" }; "ok  $What" }

# Right-clicks a control and picks an entry of the menu that opens.
function Select-Menu($Element, $Entry) {
    $r = $Element.Current.BoundingRectangle
    $p = [Drawing.Point]::new([int]($r.X + 40), [int]($r.Y + $r.Height / 2))
    $h = [IntPtr]$window.Current.NativeWindowHandle
    [void][Dilim.Native]::ScreenToClient($h, [ref]$p)
    $at = [IntPtr](($p.Y -shl 16) -bor $p.X)
    foreach ($m in 0x200, 0x204, 0x205) { [void][Dilim.Native]::PostMessageW($h, $m, [IntPtr]::Zero, $at) }
    $popup = Wait-For { Find-Popup '#32768' } "the menu with '$Entry'"
    $menu = [Dilim.Native]::Send($popup, 0x1E1, [IntPtr]::Zero, [IntPtr]::Zero)  # MN_GETHMENU
    $downs = 0
    foreach ($i in 0..([Dilim.Native]::GetMenuItemCount($menu) - 1)) {
        $state = [Dilim.Native]::GetMenuState($menu, $i, 0x400)
        if ($state -band 0x800) { continue }  # a separator; the arrow keys skip it
        ++$downs
        $text = [Text.StringBuilder]::new(200)
        [void][Dilim.Native]::GetMenuStringW($menu, $i, $text, 200, 0x400)
        if ("$text" -notlike $Entry) { continue }
        if ($state -band 3) { throw "The menu entry '$text' is disabled." }
        foreach ($key in @(0x28) * $downs + 0x0D) { [void][Dilim.Native]::PostMessageW($h, 0x100, [IntPtr]$key, [IntPtr]::Zero) }
        return
    }
    throw "The menu has no entry '$Entry'."
}
# Menus and file dialogs are ordinary windows of the program.
function Find-Popup($Class) {
    $e = $A::RootElement.FindFirst('Descendants', [Windows.Automation.AndCondition]::new(
        [Windows.Automation.PropertyCondition]::new($A::ClassNameProperty, $Class), [Windows.Automation.PropertyCondition]::new($A::ProcessIdProperty, $window.Current.ProcessId)))
    if ($e) { [IntPtr]$e.Current.NativeWindowHandle }
}
function Save-As($Path) {
    $dialog = $A::FromHandle((Wait-For { Find-Popup '#32770' } 'the save dialog'))
    $find = { param($Id, $Class) $dialog.FindFirst('Descendants', [Windows.Automation.AndCondition]::new(
        [Windows.Automation.PropertyCondition]::new($A::AutomationIdProperty, $Id), [Windows.Automation.PropertyCondition]::new($A::ClassNameProperty, $Class))) }
    $box = Wait-For { & $find '1001' 'Edit' } 'the file name box'
    Start-Sleep 1
    # The dialog only notices a name that is typed.
    $edit = [IntPtr]$box.Current.NativeWindowHandle
    [void][Dilim.Native]::Send($edit, 0x07, [IntPtr]::Zero, [IntPtr]::Zero)  # WM_SETFOCUS
    [void][Dilim.Native]::Send($edit, 0xB1, [IntPtr]::Zero, [IntPtr]-1)      # EM_SETSEL
    foreach ($c in $Path.ToCharArray()) { [void][Dilim.Native]::Send($edit, 0x102, [IntPtr][int]$c, [IntPtr]::Zero) }  # WM_CHAR
    [void][Dilim.Native]::PostMessageW([IntPtr](& $find '1' 'Button').Current.NativeWindowHandle, 0xF5, [IntPtr]::Zero, [IntPtr]::Zero)  # BM_CLICK
}
