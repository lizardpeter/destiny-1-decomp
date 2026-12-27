# SPDX-License-Identifier: GPL-2.0-or-later
# What a Forge creation says while the game runs: the lines of its story, what can be used, clocks and scores, in a
# window over the game that takes no clicks and no keys. It reads the session's journal.jsonl and writes nothing.
param([Parameter(Mandatory)][string]$Session, [string]$Title = '')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
Add-Type -Namespace Forge -Name Win -MemberDefinition @'
[StructLayout(LayoutKind.Sequential)] public struct Box { public int Left, Top, Right, Bottom; }
[StructLayout(LayoutKind.Sequential)] public struct Spot { public int X, Y; }
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Box box);
[DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr window, ref Spot spot);
[DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr window, int index);
[DllImport("user32.dll")] public static extern int SetWindowLong(IntPtr window, int index, int value);
[DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int cx, int cy, uint flags);
'@

[xml]$xaml = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        WindowStyle="None" ResizeMode="NoResize" AllowsTransparency="True" Background="Transparent" Topmost="True" ShowInTaskbar="False"
        ShowActivated="False" Focusable="False" IsHitTestVisible="False" Width="960" Height="540" Left="-4000" Top="0" FontFamily="Segoe UI" Foreground="#F4F7F8" UseLayoutRounding="True">
  <Window.Resources>
    <Style TargetType="TextBlock"><Setter Property="TextWrapping" Value="Wrap"/><Setter Property="Effect"><Setter.Value><DropShadowEffect ShadowDepth="0" BlurRadius="7" Opacity="0.95" Color="#000000"/></Setter.Value></Setter></Style>
  </Window.Resources>
  <Viewbox Stretch="Uniform">
    <Grid Width="1600" Height="900">
      <StackPanel x:Name="Score" HorizontalAlignment="Center" VerticalAlignment="Top" Margin="0,64,0,0" Visibility="Collapsed">
        <TextBlock x:Name="ScoreText" FontSize="34" FontWeight="SemiBold" TextAlignment="Center"/>
        <TextBlock x:Name="ScoreNote" FontSize="17" Foreground="#B9D6DC" TextAlignment="Center"/>
      </StackPanel>
      <StackPanel x:Name="Big" HorizontalAlignment="Center" VerticalAlignment="Top" Margin="0,190,0,0" Visibility="Collapsed">
        <TextBlock x:Name="BigText" FontSize="40" FontWeight="Light" TextAlignment="Center"/>
        <Rectangle Height="2" Width="220" Fill="#8CC9D6" Margin="0,8,0,8"/>
        <TextBlock x:Name="BigNote" FontSize="18" Foreground="#C6DDE2" TextAlignment="Center"/>
      </StackPanel>
      <StackPanel x:Name="Goal" HorizontalAlignment="Left" VerticalAlignment="Top" Margin="96,250,0,0" MaxWidth="430" Visibility="Collapsed">
        <Rectangle Height="2" Width="60" Fill="#8CC9D6" HorizontalAlignment="Left"/>
        <TextBlock x:Name="GoalText" FontSize="21" Margin="0,8,0,0"/>
      </StackPanel>
      <StackPanel x:Name="Use" HorizontalAlignment="Center" VerticalAlignment="Center" Margin="0,190,0,0" Visibility="Collapsed">
        <TextBlock x:Name="UseText" FontSize="21" FontWeight="SemiBold" TextAlignment="Center"/>
        <Grid Width="180" Height="5" Margin="0,9,0,0"><Rectangle Fill="#66000000"/><Rectangle x:Name="UseBar" Fill="#F4F7F8" HorizontalAlignment="Left" Width="0"/></Grid>
      </StackPanel>
      <StackPanel x:Name="Say" HorizontalAlignment="Center" VerticalAlignment="Bottom" Margin="0,0,0,128" MaxWidth="900" Visibility="Collapsed">
        <TextBlock x:Name="SayWho" FontSize="17" FontWeight="SemiBold" Foreground="#9FDCE8" TextAlignment="Center"/>
        <TextBlock x:Name="SayText" FontSize="24" TextAlignment="Center"/>
      </StackPanel>
    </Grid>
  </Viewbox>
</Window>
'@
$window = [Windows.Markup.XamlReader]::Load((New-Object System.Xml.XmlNodeReader $xaml))
$ui = @{}
foreach ($n in 'Score', 'ScoreText', 'ScoreNote', 'Big', 'BigText', 'BigNote', 'Goal', 'GoalText', 'Use', 'UseText', 'UseBar', 'Say', 'SayWho', 'SayText') { $ui[$n] = $window.FindName($n) }
function Show($name, [bool]$on) { $v = if ($on) { 'Visible' } else { 'Collapsed' }; if ([string]$ui[$name].Visibility -ne $v) { $ui[$name].Visibility = $v } }
function Text($name, [string]$t) { if ($ui[$name].Text -ne $t) { $ui[$name].Text = $t } }

$clock = [Diagnostics.Stopwatch]::StartNew()
function Now { $clock.Elapsed.TotalSeconds }
$s = @{ lines = New-Object System.Collections.Queue; sayUntil = 0.0; bigUntil = 0.0; goalUntil = 0.0; timer = 0.0; timerNote = ''; score = ''; scoreNote = ''; use = $false; holdFrom = -1.0; hold = 1.0
        at = 0L; rest = ''; seen = 0.0; game = $false; over = $false; handle = [IntPtr]::Zero; look = 0.0; front = $false; rect = '' }
$epoch = New-Object DateTime 1970, 1, 1, 0, 0, 0, ([DateTimeKind]::Utc)

function Big([string]$text, [string]$note, [double]$seconds) { Text 'BigText' $text; Text 'BigNote' $note; $s.bigUntil = (Now) + $seconds }

function Hear($e) {
    # What was said long before this window came up is over.
    if ($e.at -and ([DateTime]::UtcNow - $epoch).TotalMilliseconds - [double]$e.at -gt 20000) { return }
    switch ($e.type) {
        'say' { foreach ($l in $e.lines) { $s.lines.Enqueue(@{ who = [string]$l.who; text = [string]$l.text; seconds = [double]$l.seconds }) }; while ($s.lines.Count -gt 8) { [void]$s.lines.Dequeue() } }
        'step' { $s.timer = 0.0; if (-not $e.shown -and $e.title) { Text 'GoalText' ([string]$e.title); $s.goalUntil = (Now) + 9 } }
        'clock' { $n = [double]$e.seconds; $s.timer = if ($n -gt 0) { (Now) + $n } else { 0.0 }; $s.timerNote = [string]$e.text }
        'near' { Text 'UseText' ([string]$e.prompt); $s.hold = [Math]::Max(0.05, [double]$e.hold); $s.holdFrom = -1.0; $s.use = $true }
        'hold' { $s.holdFrom = Now }
        'letgo' { $s.holdFrom = -1.0 }
        'away' { $s.use = $false; $s.holdFrom = -1.0 }
        'used' { $s.holdFrom = -1.0 }
        'checkpoint' { Big 'Checkpoint' '' 3.5 }
        'wipe' { $s.lines.Clear(); $s.timer = 0.0; $s.use = $false; Big 'Everyone fell' 'This part starts over.' 5 }
        'big' { Big ([string]$e.text) ([string]$e.note) ([Math]::Max(2.0, [double]$e.seconds)) }
        'score' { $s.score = [string]$e.text; $s.scoreNote = [string]$e.note }
        'note' { Big ([string]$e.text) '' 4 }
        'complete' { $s.timer = 0.0; $s.use = $false; Big 'Complete' $Title 9 }
        'closed' { $s.over = $true }
    }
}

function Read-Journal {
    $path = Join-Path $Session 'journal.jsonl'
    if (-not [IO.File]::Exists($path)) { return }
    $f = New-Object IO.FileStream $path, 'Open', 'Read', 'ReadWrite'
    try {
        if ($f.Length -le $s.at) { return }
        [void]$f.Seek($s.at, 'Begin')
        $r = New-Object IO.StreamReader $f, ([Text.Encoding]::UTF8)
        $new = $r.ReadToEnd(); $s.at = $f.Length
    } finally { $f.Dispose() }
    $all = ($s.rest + $new) -split "`n"
    $s.rest = $all[-1]
    for ($i = 0; $i -lt $all.Count - 1; $i++) { if ($all[$i].Trim()) { try { $e = $all[$i] | ConvertFrom-Json } catch { continue }; if ($e.type -ne 'where') { Hear $e } } }
}

# Over the game's own window and only while it is in front.
function Follow-Game {
    $front = [Forge.Win]::GetForegroundWindow(); $id = [uint32]0
    [void][Forge.Win]::GetWindowThreadProcessId($front, [ref]$id)
    $name = ''
    if ($id) { try { $name = [Diagnostics.Process]::GetProcessById([int]$id).ProcessName } catch { } }
    $s.front = $name -like 'shadps4*'
    if ($s.front) {
        $s.game = $true; $s.seen = Now
        $b = New-Object Forge.Win+Box; $p = New-Object Forge.Win+Spot
        if ([Forge.Win]::GetClientRect($front, [ref]$b) -and [Forge.Win]::ClientToScreen($front, [ref]$p) -and $b.Right -gt 200) {
            $rect = "$($p.X),$($p.Y),$($b.Right),$($b.Bottom)"
            # 0x10: do not activate. The first argument after the window keeps it above everything else.
            if ($rect -ne $s.rect) { $s.rect = $rect; [void][Forge.Win]::SetWindowPos($s.handle, [IntPtr](-1), $p.X, $p.Y, $b.Right, $b.Bottom, 0x10) }
        }
    } elseif (@(Get-Process -Name shadPS4 -ErrorAction SilentlyContinue).Count) { $s.game = $true; $s.seen = Now }
    if ([IO.File]::Exists((Join-Path $Session 'ended'))) { $s.over = $true }
    if ($s.game -and (Now) - $s.seen -gt 45) { $s.over = $true }
}

function Tick {
    $now = Now
    if ($now -ge $s.look) { $s.look = $now + 0.5; Follow-Game }
    if ($s.over) { $window.Close(); return }
    Read-Journal
    if ($now -ge $s.sayUntil) {
        if ($s.lines.Count) { $l = $s.lines.Dequeue(); Text 'SayWho' $l.who; Text 'SayText' $l.text; $s.sayUntil = $now + [Math]::Max(1.5, $l.seconds) } else { Show 'Say' $false }
    }
    if ($now -lt $s.sayUntil) { Show 'Say' $true }
    Show 'Big' ($now -lt $s.bigUntil)
    Show 'Goal' ($now -lt $s.goalUntil)
    Show 'Use' $s.use
    if ($s.use) { $ui.UseBar.Width = if ($s.holdFrom -ge 0) { 180 * [Math]::Min(1.0, ($now - $s.holdFrom) / $s.hold) } else { 0 } }
    $left = $s.timer - $now
    if ($left -gt 0) { $t = [int][Math]::Ceiling($left - 0.3); Text 'ScoreText' ('{0}:{1:00}' -f [int][Math]::Floor($t / 60), ($t % 60)); Text 'ScoreNote' $(if ($s.score) { $s.score } else { $s.timerNote }) }
    elseif ($s.score) { Text 'ScoreText' $s.score; Text 'ScoreNote' $s.scoreNote }
    Show 'Score' ($left -gt 0 -or [bool]$s.score)
    $on = if ($s.front) { 1.0 } else { 0.0 }
    if ($window.Opacity -ne $on) { $window.Opacity = $on }
}

$window.Add_SourceInitialized({
    $s.handle = (New-Object Windows.Interop.WindowInteropHelper $window).Handle
    # Layered, let clicks through, never active, not among the windows of Alt+Tab.
    $flags = 0x80000 -bor 0x20 -bor 0x08000000 -bor 0x80
    [void][Forge.Win]::SetWindowLong($s.handle, -20, ([Forge.Win]::GetWindowLong($s.handle, -20) -bor $flags))
    if (([Forge.Win]::GetWindowLong($s.handle, -20) -band $flags) -ne $flags) { $window.Close() }
})
$timer = New-Object Windows.Threading.DispatcherTimer
$timer.Interval = [TimeSpan]::FromMilliseconds(80)
$timer.Add_Tick({ try { Tick } catch { [IO.File]::AppendAllText((Join-Path $Session 'captions.log'), "$([DateTime]::Now.ToString('s')) $($_.Exception.Message) $($_.InvocationInfo.ScriptLineNumber)`r`n") } })
$window.Opacity = 0
$timer.Start()
[void]$window.ShowDialog()
$timer.Stop()
