# Dedicated fixtures only. This script moves the pointer and clicks the samples.
param([switch]$Stage)
$ErrorActionPreference='Stop'
$fixturePath="$PSScriptRoot\..\..\build\tests\fixture.exe"
if (!(Test-Path -LiteralPath $fixturePath -PathType Leaf)) {
    & "$PSScriptRoot\..\fixture.ps1"
}
. "$PSScriptRoot\ExplorerProbeBase.ps1"
function Assert-Case($condition,$message) {
    if (!$condition) { throw "FAIL $message" }
    "PASS $message"
}
function Hidden-Source($h) { [ExProbe]::Opacity($h) -like '0/*' }
function Own-Planes {
    foreach ($h in [ExProbe]::Top()) {
        if ([ExProbe]::Pid($h) -eq $spin.Id -and [ExProbe]::Class($h) -eq 'SpinAny.Plane' -and
            [ExProbe]::IsWindowVisible($h)) { $h }
    }
}
function Sample-Color($x,$y) {
    $dc=[ExProbe]::GetDC([IntPtr]::Zero)
    try { return [ExProbe]::GetPixel($dc,$x,$y) } finally { [void][ExProbe]::ReleaseDC([IntPtr]::Zero,$dc) }
}
function Hover-Card($h) {
    $r=[ExProbe]::Rect($h)
    $x=[int]($r.L+$r.W/2)
    $y=[int]($r.T+$r.H/2)
    if ([ExProbe]::RootHit($x,$y) -ne $h) { throw "Card $h obscured $r hit=$([ExProbe]::RootHit($x,$y))" }
    [ExProbe]::Warp($x,$y)
    $script:lastOwnCursor=[ExProbe]::Cursor()
}
$owned=@()
try {
    $exe=if ($Stage) { "$PWD\build\SpinAny.exe" } else { "$PWD\SpinAny.exe" }
    Start-ExSpin $exe
    foreach ($i in 0,1) {
        $proc=Start-Process -FilePath $fixturePath -WindowStyle Hidden -PassThru
        Wait-Ex { $script:h=Find-ExWindow 'SpinAnyFixture' $proc; $h -and [ExProbe]::IsWindowVisible($h) } 'fixture'
        $owned+=@{p=$proc;w=$h}
        [void][ExProbe]::SetWindowPos($h,0,(500+550*$i),350,460,340,0)
        Start-Sleep -Milliseconds 150
        [void][ExProbe]::SetWindowPos($h,-1,0,0,0,0,19)
        Hover-Card $h
        if ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $h) {throw 'Fixture obscured'}
        [ExProbe]::MouseInput(2,0)
        [ExProbe]::MouseInput(4,0)
        Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $h } 'activate dedicated fixture'
        [void][ExProbe]::SetWindowPos($h,-2,0,0,0,0,19)
        Set-ExMods 0xA2 0xA4 $h
        try {
            if ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $h) {throw 'Fixture obscured before zoom'}
            [ExProbe]::MouseInput(0x800,-120)
        } finally { Stop-ExMods }
        Wait-Ex { Hidden-Source $h } 'initial projection'
        Send-Ex $control 0x111 (40+$i)
        Start-Sleep -Milliseconds 460
        if (!$i) { $a=$h; $left=$plane }
        else { $b=$h; $right=@(Own-Planes | Where-Object { $_ -ne $left })[0] }
    }
    $leftDock=[ExProbe]::Rect($left)
    "Docked $leftDock and $([ExProbe]::Rect($right))"
    $outsideX=[int](($leftDock.R+[ExProbe]::Rect($a).L)/2)
    $outsideY=[int]($leftDock.T+$leftDock.H/2)
    Assert-Case (([ExProbe]::Style($left,-20) -band 8) -and ([ExProbe]::Style($right,-20) -band 8)) 'both cards topmost'
    Hover-Card $left
    Start-Sleep -Milliseconds 65
    Hover-Card $right
    Start-Sleep -Milliseconds 90
    Assert-Case ((Hidden-Source $a) -and (Hidden-Source $b)) 'quick pass keeps both sources veiled'
    Wait-Ex { !(Hidden-Source $b) -and ![ExProbe]::IsWindowVisible($right) } 'right native reveal'
    Assert-Case ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $b) 'right trigger is outside the revealed native window'
    Start-Sleep -Milliseconds 750
    $here=[ExProbe]::Cursor()
    Assert-Case ($here.X -eq $lastOwnCursor.X -and $here.Y -eq $lastOwnCursor.Y) 'cursor stayed at the original trigger'
    Assert-Case (!(Hidden-Source $b) -and ![ExProbe]::IsWindowVisible($right)) 'stationary cursor at trigger keeps native window revealed'
    $top=[ExProbe]::Top()
    "left index=$([array]::IndexOf($top,$left)) style=$([ExProbe]::Style($left,-20)) source index=$([array]::IndexOf($top,$b)) style=$([ExProbe]::Style($b,-20)) fg=$([ExProbe]::GetForegroundWindow()) b=$b"
    Assert-Case (([ExProbe]::Style($left,-20) -band 8) -eq 0 -and
        [array]::IndexOf($top,$left) -gt [array]::IndexOf($top,$b)) 'standby below expanded native'
    Assert-Case ([ExProbe]::GetForegroundWindow() -eq $b) 'right fixture supplies foreground for the background reveal'
    Hover-Card $left
    Wait-Ex {
        if (!(Hidden-Source $a) -and !(Hidden-Source $b)) {throw 'Both native windows revealed'}
        !(Hidden-Source $a) -and (Hidden-Source $b)
    } 'exclusive reveal'
    Assert-Case (![ExProbe]::IsWindowVisible($left)) 'preempted without overlapping natives'
    Start-Sleep -Milliseconds 750
    Assert-Case (!(Hidden-Source $a) -and ![ExProbe]::IsWindowVisible($left)) 'stationary cursor keeps the second native window revealed'
    Assert-Case ([ExProbe]::GetForegroundWindow() -eq $b) 'hovering a background fixture preserves keyboard focus'
    Assert-Case (([ExProbe]::RootHit($outsideX,$outsideY)) -notin @($a,$b,$left,$right)) 'departure point is outside all test windows'
    [ExProbe]::Warp($outsideX,$outsideY)
    $script:lastOwnCursor=[ExProbe]::Cursor()
    Wait-Ex { (Hidden-Source $a) -and [ExProbe]::IsWindowVisible($left) } 'leaving the trigger directly collapses without entering native window'
    Assert-Case $true 'leaving the trigger directly collapses without entering native window'
    Start-Sleep -Milliseconds 350
    Hover-Card $left
    Wait-Ex { !(Hidden-Source $a) -and ![ExProbe]::IsWindowVisible($left) } 'left native reveal again'
    Hover-Card $a
    Start-Sleep -Milliseconds 450
    Assert-Case (!(Hidden-Source $a)) 'cursor can enter the revealed native window after waiting'
    Assert-Case ([ExProbe]::GetForegroundWindow() -eq $b) 'moving onto the revealed fixture preserves keyboard focus'
    Assert-Case ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -eq $a) 'click point hits the revealed fixture'
    [ExProbe]::MouseInput(2,0)
    [ExProbe]::MouseInput(4,0)
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $a } 'click transfers focus to the revealed fixture'
    Start-Sleep -Milliseconds 350
    Assert-Case (!(Hidden-Source $a)) 'click activates the native window and keeps it revealed'
    [ExProbe]::Warp($outsideX,$outsideY)
    $script:lastOwnCursor=[ExProbe]::Cursor()
    Wait-Ex { (Hidden-Source $a) -and [ExProbe]::IsWindowVisible($left) } 'leave native window to collapse'
    Start-Sleep -Milliseconds 600
    Assert-Case ((Hidden-Source $a) -and ([ExProbe]::Style($right,-20) -band 8)) 'native stays docked after leaving and topmost is restored'
    Send-Ex $control 0x111 32
    Start-Sleep -Milliseconds 300
    # Exercise the actual modifier and click threshold on the dedicated source.
    if ([ExProbe]::GetForegroundWindow() -ne $a) {
        Hover-Card $left
        if ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $left) { throw 'Projection obscured' }
        [ExProbe]::MouseInput(2,0)
        [ExProbe]::MouseInput(4,0)
        Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $a } 'activate source'
    }
    Hover-Card $left
    try {
        Set-ExMods 0xA2 0xA4 $a
        if ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $left) { throw 'Lost projection' }
        [ExProbe]::MouseInput(8,0)
        try { Start-Sleep -Milliseconds 290 } finally { [ExProbe]::MouseInput(16,0) }
        Start-Sleep -Milliseconds 150
        $menu=Find-ExWindow '#32768' $spin
        Assert-Case (!$menu -or ![ExProbe]::IsWindowVisible($menu)) 'long stationary right press suppresses menu'
        $before=[ExProbe]::Rect($left)
        if ([ExProbe]::RootHit($lastOwnCursor.X,$lastOwnCursor.Y) -ne $left) { throw 'Lost projection' }
        [ExProbe]::MouseInput(2,0)
        try {
            Start-Sleep -Milliseconds 60
            [ExProbe]::MoveActual(($lastOwnCursor.X+80),$lastOwnCursor.Y)
            Start-Sleep -Milliseconds 130
            $after=[ExProbe]::Rect($left)
            Assert-Case ($before.L+80 -eq $after.L -and $before.W -eq $after.W) 'center left drag translates'
            [ExProbe]::MoveActual(6,$lastOwnCursor.Y)
            $script:lastOwnCursor=[ExProbe]::Cursor()
            Wait-Ex { $script:hint=Find-ExWindow 'SpinAny.Hint' $spin; $hint -and [ExProbe]::IsWindowVisible($hint) } 'magnetic preview'
        } finally { [ExProbe]::MouseInput(4,0) }
        Start-Sleep -Milliseconds 320
        Assert-Case (([ExProbe]::Rect($left).L -eq 0) -and ([ExProbe]::Rect($left).W -lt 140)) 'auto dock on release'
    } finally { Stop-ExMods }
    Send-Ex $control 0x111 32
    Start-Sleep -Milliseconds 350
    Send-Ex $control 0x111 23
    Wait-Ex { @(Own-Planes).Count -eq 3 } 'clone'
    $tile=@(Own-Planes | Where-Object {$_ -ne $left -and $_ -ne $right})[0]
    Send-Ex $control 0x111 34
    Send-Ex $control 0x111 150
    Start-Sleep -Milliseconds 120
    $r=[ExProbe]::Rect($tile)
    $x=$r.R-55
    $y=$r.T+120
    Assert-Case (([ExProbe]::Style($tile,-20) -band 8) -and [ExProbe]::RootHit($x,$y) -eq $tile) 'pinned live clone'
    $pixel=Sample-Color $x $y
    Send-Ex $control 0x111 35
    Wait-Ex { [ExProbe]::RootHit($x,$y) -ne $tile } 'click through'
    Start-Sleep -Milliseconds 200
    $transparent=Sample-Color $x $y
    Assert-Case ($pixel -eq $transparent) "click-through retains composited pixels $pixel / $transparent"
    try {
        Set-ExMods 0xA2 0xA4 $a
        Wait-Ex { [ExProbe]::RootHit($x,$y) -eq $tile } 'temporary modifier grab'
    } finally { Stop-ExMods }
    Wait-Ex { [ExProbe]::RootHit($x,$y) -ne $tile } 'click through restored'
    Send-Ex $control 0x111 35
    Wait-Ex { [ExProbe]::RootHit($x,$y) -eq $tile } 'click through disabled'
    Assert-Case $true 'modifier temporarily restores hit testing'
    [void][ExProbe]::ShowWindowAsync($a,6)
    Wait-Ex { @(Own-Planes).Count -eq 1 -and [ExProbe]::GetProp($a,'SpinAny.Veil') -eq 0 } 'minimized source releases all clones'
    Assert-Case (Hidden-Source $b) 'other source unaffected by minimization'
} finally {
    if ($spin -and !$spin.HasExited -and $control) {Send-Ex $control 16; [void]$spin.WaitForExit(4000)}
    foreach ($f in $owned) { if ([ExProbe]::Pid($f.w) -eq $f.p.Id) { Send-Ex $f.w 16 } }
    Restore-ExDesktop
}
