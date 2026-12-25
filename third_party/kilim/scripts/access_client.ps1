# Reads examples/smoke_access from another process, through Windows' own UI Automation
# client, and does what a screen reader does for its user. Usage: access_client.ps1 PROGRAM
param([string]$program)
$ErrorActionPreference = 'Stop'
$libs = 'UIAutomationClient', 'UIAutomationTypes', 'WindowsBase'
Add-Type -AssemblyName $libs
Add-Type -ReferencedAssemblies $libs -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows.Automation;
public static class Heard {
  static List<string> all = new List<string>();
  static void Add(string s) { lock (all) all.Add(s); }
  public static string Take() { lock (all) { string s = string.Join("; ", all); all.Clear(); return s; } }
  public static void Start(AutomationElement window) {
    Automation.AddAutomationFocusChangedEventHandler((s, e) => { try { Add("focus " + ((AutomationElement)s).Current.Name); } catch (ElementNotAvailableException) { } });
    Automation.AddAutomationPropertyChangedEventHandler(window, TreeScope.Subtree, (s, e) => Add(e.Property.ProgrammaticName + " " + e.NewValue),
      TogglePattern.ToggleStateProperty, ValuePattern.ValueProperty);
  }
}

// The newer client, which NVDA uses too: unlike .NET's it lets go of every element at once.
[ComImport, Guid("30cbe57d-d9d0-452a-ab13-7ac5ac4825ee"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IClient {
  void CompareElements(); void CompareRuntimeIds(); void GetRootElement();
  IElement ElementFromHandle(IntPtr window);
  void ElementFromPoint(); void GetFocusedElement(); void GetRootElementBuildCache(); void ElementFromHandleBuildCache();
  void ElementFromPointBuildCache(); void GetFocusedElementBuildCache(); void CreateTreeWalker();
  IWalker ControlViewWalker();
}
[ComImport, Guid("d22108aa-8ac5-49a5-837b-37bbb3d7591e"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IElement {
  void SetFocus(); void GetRuntimeId(); void FindFirst(); void FindAll(); void FindFirstBuildCache(); void FindAllBuildCache(); void BuildUpdatedCache();
  object GetCurrentPropertyValue(int id);
}
[ComImport, Guid("4042c624-389c-4afc-a630-9df854a541fc"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IWalker {
  void GetParentElement(); IElement GetFirstChildElement(IElement e); void GetLastChildElement(); IElement GetNextSiblingElement(IElement e);
}
public static class Reader {
  static IWalker walk; static int seen;
  static void Read(IElement e) {
    if ((string)e.GetCurrentPropertyValue(30005) != null) seen++;
    for (IElement k = walk.GetFirstChildElement(e); k != null; ) { Read(k); IElement n = walk.GetNextSiblingElement(k); Marshal.ReleaseComObject(k); k = n; }
  }
  public static int Times(IntPtr window, int n) {
    IClient c = (IClient)Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("ff48dba4-60ef-4201-aa87-54103eef594e")));
    walk = c.ControlViewWalker();
    IElement w = c.ElementFromHandle(window);
    while (n-- > 0) Read(w);
    Marshal.ReleaseComObject(w);
    return seen;
  }
}
'@
$script:bad = 0
function Check($got, $want, $what) {
  if ($got -ceq $want) { "ok: $what" } else { $script:bad++; "FAIL: $what`n  got:  $got`n  want: $want" }
}
function Pattern($e, $type) {
  $p = $null
  if ($e.TryGetCurrentPattern($type::Pattern, [ref]$p)) { $p }
}
$toggle = [Windows.Automation.TogglePattern]; $value = [Windows.Automation.ValuePattern]; $item = [Windows.Automation.SelectionItemPattern]
$walk = [Windows.Automation.TreeWalker]::ControlViewWalker
function Say($e) {
  $c = $e.Current
  $s = $c.ControlType.ProgrammaticName.Substring(12) + ' ' + $c.Name
  if ($p = Pattern $e $toggle) { $s += ' ' + $p.Current.ToggleState }
  if ($p = Pattern $e $value) { $s += ' =' + $p.Current.Value }
  if (-not $c.IsEnabled) { $s += ' off' }
  if (($p = Pattern $e $item) -and $p.Current.IsSelected) { $s += ' selected' }
  $s
}
function Inside($e) {
  $k = $walk.GetFirstChild($e)
  while ($k) { if ($k.Current.ControlType.ProgrammaticName -ne 'ControlType.TitleBar') { $k }; $k = $walk.GetNextSibling($k) }
}
function Until($what, $test) {
  foreach ($i in 1..50) { if (& $test) { return }; Start-Sleep -Milliseconds 100 }
  $script:bad++; "FAIL: $what did not happen in 5 s"
}

$p = Start-Process $program -PassThru -NoNewWindow -RedirectStandardOutput access.txt
# Kept, or its exit code is not.
$null = $p.Handle
Until 'the window' { $p.Refresh(); $p.MainWindowHandle -ne 0 }
$w = [Windows.Automation.AutomationElement]::FromHandle($p.MainWindowHandle)
Check $w.Current.Name 'Access' 'the title'
$all = @(Inside $w)
Check (($all | ForEach-Object { Say $_ }) -join '; ') 'Button Save; Button Undo off; CheckBox Start with Windows Off; Edit Name =loser; Spinner Font size =12; List Tasks' 'names, roles and states'
$save, $undo, $start, $name, $size, $tasks = $all
$rows = @(Inside $tasks)
Check (($rows | ForEach-Object { Say $_ }) -join '; ') 'Text Today; ListItem Write the docs, kilim; ListItem Ship it; ListItem Rest' 'the rows'
Check $walk.GetParent($rows[1]).Current.Name 'Tasks' 'a row is in its list'
Check $walk.GetPreviousSibling($rows[2]).Current.Name 'Write the docs, kilim' 'back from a row'
Check $walk.GetLastChild($tasks).Current.Name 'Rest' 'the last row'
Check $walk.GetPreviousSibling($start).Current.Name 'Undo' 'back from a widget'

$r = $start.Current.BoundingRectangle
$in = $w.Current.BoundingRectangle
Check ($in.Contains($r) -and $r.Width -gt 50 -and $r.Height -gt 10) $true "a place in the window: $r in $in"
$at = New-Object Windows.Point ($r.X + 5), ($r.Y + 5)
Check ([Windows.Automation.AutomationElement]::FromPoint($at).Current.Name) 'Start with Windows' 'what is under a point'

[Heard]::Start($w)
$name.SetFocus()
Until 'the focus' { $name.Current.HasKeyboardFocus }
Start-Sleep -Milliseconds 300
Check ([Heard]::Take()) 'focus Name' 'the focus is told'
Check $save.Current.HasKeyboardFocus $false 'and only one has it'
Check ([Windows.Automation.AutomationElement]::FocusedElement.Current.Name) 'Name' 'the focused element'

(Pattern $save ([Windows.Automation.InvokePattern])).Invoke()
Until 'the click' { (Get-Content access.txt) -contains 'saved' }
(Pattern $start $toggle).Toggle()
Check (Say $start) 'CheckBox Start with Windows On' 'turned over'
(Pattern $name $value).SetValue('kilim')
Check (Say $name) 'Edit Name =kilim' 'a text put in'
(Pattern $name $value).SetValue('kilim app')
Check (Say $name) 'Edit Name =kilim app' 'a longer one'
(Pattern $size $value).SetValue('8')
(Pattern $size $value).SetValue('20')
Check (Say $size) 'Spinner Font size =20' 'a number put in'
(Pattern $rows[2] $item).Select()
Check (Say $rows[2]) 'ListItem Ship it selected' 'a row chosen'
$chosen = (Pattern $tasks ([Windows.Automation.SelectionPattern])).Current.GetSelection()
Check ($chosen | ForEach-Object { $_.Current.Name }) 'Ship it' 'the list says which'
Check (Pattern $rows[2] $item).Current.SelectionContainer.Current.Name 'Tasks' 'and the row in which list'
try { (Pattern $undo ([Windows.Automation.InvokePattern])).Invoke(); Check 'clicked' 'refused' 'a button that is off' } catch { "ok: a button that is off: $($_.Exception.InnerException.GetType().Name)" }
Start-Sleep -Milliseconds 300
# A text that grew is not told: a reader says the letters typed by itself.
$heard = [Heard]::Take() -replace '\w+PatternIdentifiers\.'
Check $heard 'focus Save; focus Start with Windows; ToggleStateProperty 1; focus Name; ValueProperty kilim; focus Font size; ValueProperty 8; ValueProperty 20; focus Tasks; focus Ship it' 'what the reader heard of'
Check ((Get-Content access.txt) -join '; ') 'saved; start true; name ; name kilim; name ; name kilim app; size 8.0; size 20.0; row 2' 'what the app heard of'

[Windows.Automation.Automation]::RemoveAllEventHandlers()
# A reader asks all day long: what it let go of must not stay.
"$([Reader]::Times($p.MainWindowHandle, 60)) read"
Remove-Variable all, rows, save, undo, start, name, size, tasks, chosen
[GC]::Collect(); [GC]::WaitForPendingFinalizers()
Start-Sleep -Milliseconds 300
$p.CloseMainWindow() | Out-Null
if (-not $p.WaitForExit(5000)) { $script:bad++; 'FAIL: it did not close'; $p.Kill() }
$last = Get-Content access.txt | Select-Object -Last 1
$last
Check ([int]($last -replace '\D') -lt 100) $true 'elements are let go of'
"exit code $($p.ExitCode)"
if ($script:bad) { exit 1 }
