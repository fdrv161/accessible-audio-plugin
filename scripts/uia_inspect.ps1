<#
.SYNOPSIS
  Shows what screen readers get from a plugin window through UI Automation:
  names, roles, values and states, focusable elements without a name, and the
  focus changes while you use the plugin. Windows only, nothing to install.

.DESCRIPTION
  Uses the UI Automation client built into Windows (.NET Framework), the same
  data NVDA and Narrator read. Output is plain lines, one element per line,
  without colours or drawing characters, so it is easy to hear with a screen reader.

  Modes:
    List   lists JUCE windows (plugin editors, standalone apps) on screen.
    Tree   prints the accessibility tree of one window and reports problems.
    Watch  polls focus and element properties every 150 ms and reports observed
           changes in focus, name, value, toggle state and range value.

  A JUCE window is found by its window class name, which starts with "JUCE_".
  For other frameworks pass -Title to inspect any window.

  Exit codes: 0 done, no problems; 1 problems found (Tree); 2 nothing found or bad arguments.

.PARAMETER Mode
  List, Tree or Watch. Default: Tree.
.PARAMETER Process
  Process name without .exe, for example reaper. Watch also accepts a process ID.
.PARAMETER Title
  Part of a top-level window title. Watch only reports focus within matching windows.
  In Tree, a matching JUCE window is preferred over the top-level window itself.
.PARAMETER Index
  Which JUCE window to use when several are found (numbers from -Mode List). Default 1.
.PARAMETER Depth
  Maximum tree depth for Tree. Default 30.
.PARAMETER Seconds
  How long Watch runs. Default 60.
.PARAMETER Delay
  Seconds to wait before starting, to switch to the plugin window. Default 0.
.PARAMETER LogFile
  Also append all output to this text file (UTF-8).

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File uia_inspect.ps1 -Mode List
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File uia_inspect.ps1 -Mode Tree -Process reaper
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File uia_inspect.ps1 -Mode Watch -Seconds 90 -Delay 5 -LogFile focus-log.txt
  Start it, switch to the plugin within 5 seconds and use it; then read focus-log.txt.
#>
[CmdletBinding()]
param(
    [ValidateSet('List', 'Tree', 'Watch')] [string] $Mode = 'Tree',
    [string] $Process = '',
    [string] $Title = '',
    [int] $Index = 1,
    [int] $Depth = 30,
    [int] $Seconds = 60,
    [int] $Delay = 0,
    [string] $LogFile = ''
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$AE = [System.Windows.Automation.AutomationElement]

function Write-Line([string] $text) {
    Write-Output $text
    if ($LogFile) { Add-Content -LiteralPath $LogFile -Value $text -Encoding UTF8 }
}

function Get-Pattern($element, $pattern) {
    $result = $null
    if ($element.TryGetCurrentPattern($pattern, [ref] $result)) { return $result }
    return $null
}

function Get-ProcessName([int] $id) {
    try { return (Get-Process -Id $id).ProcessName } catch { return "process $id" }
}

# One spoken-style line: role, name, value and states, plus problems.
function Describe($element) {
    $c = $element.Current
    $role = $c.ControlType.ProgrammaticName -replace '^ControlType\.', ''
    $name = $c.Name
    $parts = @()
    if ($name) { $parts += "$role `"$name`"" } else { $parts += "$role (no name)" }

    $value = Get-Pattern $element ([System.Windows.Automation.ValuePattern]::Pattern)
    $range = Get-Pattern $element ([System.Windows.Automation.RangeValuePattern]::Pattern)
    $toggle = Get-Pattern $element ([System.Windows.Automation.TogglePattern]::Pattern)
    $selItem = Get-Pattern $element ([System.Windows.Automation.SelectionItemPattern]::Pattern)
    $expand = Get-Pattern $element ([System.Windows.Automation.ExpandCollapsePattern]::Pattern)

    $valueText = ''; $valueReadOnly = $false; $rangeValue = $null; $toggleState = $null
    if ($value) {
        $v = $value.Current
        $valueText = $v.Value; $valueReadOnly = $v.IsReadOnly
        $parts += "value `"$valueText`" (read-only: $valueReadOnly)"
    }
    if ($range) {
        $r = $range.Current
        $rangeValue = $r.Value
        $parts += "range value $rangeValue of $($r.Minimum) to $($r.Maximum)"
    }
    if ($toggle) {
        $toggleState = $toggle.Current.ToggleState
        $parts += "toggle $toggleState"
    }
    if ($selItem -and $selItem.Current.IsSelected) { $parts += 'selected' }
    if ($expand) { $parts += "$($expand.Current.ExpandCollapseState)" }
    if ($c.IsKeyboardFocusable) { $parts += 'focusable' }
    if ($c.HasKeyboardFocus) { $parts += 'HAS FOCUS' }
    if (-not $c.IsEnabled) { $parts += 'disabled' }
    if ($c.IsOffscreen) { $parts += 'offscreen' }
    if ($c.HelpText) { $parts += "help `"$($c.HelpText)`"" }

    $problems = @()
    if ($c.IsKeyboardFocusable -and $c.IsEnabled -and -not $name) {
        $problems += 'PROBLEM: focusable element without a name (defect CTL-01)'
    }
    if ($range -and -not $value) {
        $problems += 'NOTE: number only, no text value: screen readers may read a bare number (CTL-02)'
    }
    if (($role -eq 'Slider' -or $range) -and $valueText -match '^[+-]?(?:[0-9]+(?:[.,][0-9]+)?|[.,][0-9]+)\z') {
        $problems += 'NOTE: value text is a bare number without units (CTL-02)'
    }
    if ($toggle -and $value -and $valueReadOnly) {
        $problems += 'PROBLEM: toggle exposes a read-only value, which NVDA may announce (defect CTL-09)'
    }

    return [pscustomobject]@{ Line = ($parts -join ', ') + '.'; Problems = $problems; Name = $name; Value = $valueText;
                              Focusable = [bool] $c.IsKeyboardFocusable; ToggleState = $toggleState; RangeValue = $rangeValue }
}

# HWND-backed elements only: fast search for JUCE windows inside host windows.
function Find-JuceWindows {
    $hwndWalker = New-Object System.Windows.Automation.TreeWalker (
        New-Object System.Windows.Automation.NotCondition (
            New-Object System.Windows.Automation.PropertyCondition ($AE::NativeWindowHandleProperty, 0)))

    $found = New-Object System.Collections.ArrayList
    try {
        $tops = $AE::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children,
                                         [System.Windows.Automation.Condition]::TrueCondition)
    } catch { $script:readErrors++; return ,$found }
    foreach ($top in $tops) {
        try {
            if ($Process -and (Get-ProcessName $top.Current.ProcessId) -ne $Process) { continue }
            if ($Title -and $top.Current.Name -notlike "*$Title*") { continue }
        } catch { $script:readErrors++; continue }
        $stack = New-Object System.Collections.Stack
        $stack.Push(@($top, 0, $false))
        while ($stack.Count -gt 0) {
            $item = $stack.Pop()
            $el = $item[0]; $level = $item[1]; $insideJuce = $item[2]
            $isJuce = $false
            try { $isJuce = $el.Current.ClassName -like 'JUCE_*' } catch { $script:readErrors++ }
            if ($isJuce -and -not $insideJuce) { [void] $found.Add($el) }
            if ($level -ge 12) { continue }
            try { $child = $hwndWalker.GetFirstChild($el) } catch { $script:readErrors++; $child = $null }
            while ($child -ne $null) {
                $stack.Push(@($child, ($level + 1), ($insideJuce -or $isJuce)))
                try { $child = $hwndWalker.GetNextSibling($child) } catch { $script:readErrors++; $child = $null }
            }
        }
    }
    return ,$found
}

function Get-TitledWindow {
    try {
        $tops = $AE::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children,
                                         [System.Windows.Automation.Condition]::TrueCondition)
    } catch { $script:readErrors++; return $null }
    foreach ($top in $tops) {
        try {
            if ($Process -and (Get-ProcessName $top.Current.ProcessId) -ne $Process) { continue }
            if ($top.Current.Name -like "*$Title*") { return $top }
        } catch { $script:readErrors++ }
    }
    return $null
}

function Test-WatchTarget($element, [int] $processId) {
    if ($Process -and $Process -ne [string] $processId -and (Get-ProcessName $processId) -ne $Process) {
        return $false
    }
    if (-not $Title) { return $true }

    # Walk raw parents to the desktop child, including non-control elements.
    $desktop = $AE::RootElement
    $walker = [System.Windows.Automation.TreeWalker]::RawViewWalker
    while ($null -ne $element -and -not $desktop.Equals($element)) {
        $parent = $walker.GetParent($element)
        if ($desktop.Equals($parent)) {
            return ([string] $element.Current.Name).IndexOf($Title, [StringComparison]::OrdinalIgnoreCase) -ge 0
        }
        $element = $parent
    }
    return $false
}

if ($Delay -gt 0) {
    Write-Line "Waiting $Delay seconds. Switch to the plugin window now."
    Start-Sleep -Seconds $Delay
}

if ($Mode -eq 'Watch') {
    Write-Line "Watching for $Seconds seconds. Polling focus and properties every 150 ms; brief changes may be missed."
    $end = (Get-Date).AddSeconds($Seconds)
    $lastId = $null; $last = $null
    while ((Get-Date) -lt $end) {
        try {
            $focused = $AE::FocusedElement
            if ($null -ne $focused -and (Test-WatchTarget $focused $focused.Current.ProcessId)) {
                $id = ($focused.GetRuntimeId() -join '.')
                $d = Describe $focused
                $time = (Get-Date).ToString('HH:mm:ss')
                if ($id -ne $lastId) {
                    $app = Get-ProcessName $focused.Current.ProcessId
                    Write-Line "$time Focus in ${app}: $($d.Line)"
                    foreach ($p in $d.Problems) { Write-Line "  $p" }
                } else {
                    if ($d.Name -cne $last.Name) { Write-Line "$time Name changed: `"$($d.Name)`"" }
                    if ($d.Value -cne $last.Value) { Write-Line "$time Value changed: `"$($d.Value)`"" }
                    if ($d.ToggleState -ne $last.ToggleState) { Write-Line "$time Toggle state changed: $($d.ToggleState)" }
                    if ($d.RangeValue -ne $last.RangeValue) { Write-Line "$time Range value changed: $($d.RangeValue)" }
                }
                $lastId = $id; $last = $d
            } else {
                $lastId = $null; $last = $null
            }
        } catch { }
        Start-Sleep -Milliseconds 150
    }
    Write-Line 'Watch finished.'
    exit 0
}

$readErrors = 0
$windows = Find-JuceWindows

if ($Mode -eq 'List') {
    if ($windows.Count -eq 0) {
        Write-Line 'No JUCE windows found. Open the plugin window (or the standalone app) and try again, or use -Title for other frameworks.'
        exit 2
    }
    $n = 0
    foreach ($w in $windows) {
        $n++
        $c = $w.Current
        Write-Line "Window $n. Name `"$($c.Name)`", program $(Get-ProcessName $c.ProcessId), class $($c.ClassName)."
    }
    Write-Line "Found $n JUCE windows. Use -Mode Tree -Index N to inspect one."
    exit 0
}

# Tree
$target = $null
if ($windows.Count -ge $Index -and $Index -ge 1) {
    $target = $windows[$Index - 1]
} elseif ($Title) {
    $target = Get-TitledWindow
}
if ($target -eq $null) {
    if ($readErrors -gt 0) { Write-Warning "UI Automation traversal/read errors: $readErrors." }
    Write-Error 'No window to inspect. Open the plugin window, then use -Mode List, or pass -Title with part of the window title.' -ErrorAction Continue
    exit 2
}

$heading = 'Tree of selected window'
try {
    $c = $target.Current
    $heading = "Tree of `"$($c.Name)`" in $(Get-ProcessName $c.ProcessId)"
} catch { $readErrors++ }
Write-Line "$heading. Control view, depth up to $Depth."
$walker = [System.Windows.Automation.TreeWalker]::ControlViewWalker
$count = 0; $focusable = 0; $problemCount = 0; $noteCount = 0
$names = @{}
$stack = New-Object System.Collections.Stack
$stack.Push(@($target, 1))
$ordered = New-Object System.Collections.ArrayList
# Depth-first, children in screen-reader order.
while ($stack.Count -gt 0) {
    $item = $stack.Pop()
    $el = $item[0]; $level = $item[1]
    [void] $ordered.Add(@($el, $level))
    if ($level -ge $Depth) { continue }
    $children = New-Object System.Collections.ArrayList
    try { $child = $walker.GetFirstChild($el) } catch { $readErrors++; $child = $null }
    while ($child -ne $null) {
        [void] $children.Add($child)
        try { $child = $walker.GetNextSibling($child) } catch { $readErrors++; $child = $null }
    }
    for ($i = $children.Count - 1; $i -ge 0; $i--) { $stack.Push(@($children[$i], ($level + 1))) }
}

foreach ($entry in $ordered) {
    $el = $entry[0]; $level = $entry[1]
    try { $d = Describe $el } catch { $readErrors++; continue }
    $count++
    if ($d.Focusable) {
        $focusable++
        if ($d.Name) { $names[$d.Name] = 1 + [int] $names[$d.Name] }
    }
    Write-Line "Level $level. $($d.Line)"
    foreach ($p in $d.Problems) {
        Write-Line "  $p"
        if ($p.StartsWith('PROBLEM')) { $problemCount++ } else { $noteCount++ }
    }
}

foreach ($key in $names.Keys) {
    if ($names[$key] -gt 1) {
        Write-Line "NOTE: $($names[$key]) focusable elements share the name `"$key`": the user cannot tell them apart (CTL-04)."
        $noteCount++
    }
}

Write-Line "Summary: $count elements, $focusable focusable, $problemCount problems, $noteCount notes."
if ($readErrors -gt 0) { Write-Warning "UI Automation traversal/read errors: $readErrors." }
if ($count -eq 0) {
    Write-Error 'No elements could be read from the selected window.' -ErrorAction Continue
    exit 2
}
Write-Line 'Not visible to this tool: JUCE descriptions (UIA FullDescription) and spoken notifications. Check those with NVDA.'
if ($problemCount -gt 0) { exit 1 }
exit 0
