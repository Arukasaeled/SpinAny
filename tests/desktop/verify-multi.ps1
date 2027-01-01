# Opt-in desktop test. Run from the project root in an idle interactive session.
param([switch]$Stage)
. "$PSScriptRoot\ExplorerProbeBase.ps1"
function Wait-Flip($label) {
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $min=$explorerView.W
    do {
        $min=[math]::Min($min,[ExProbe]::Rect($plane).W)
        if ($min -lt $explorerView.W*.8) { "PASS $label width=$min"; return }
        Start-Sleep -Milliseconds 5
    } while ($watch.ElapsedMilliseconds -lt 2500)
    throw "No $label transition, min width=$min"
}
function Get-Planes([switch]$All) {
    foreach ($w in [ExProbe]::Top()) {
        if ([ExProbe]::Pid($w) -eq $spin.Id -and [ExProbe]::Class($w) -eq 'SpinAny.Plane' -and
            ($All -or [ExProbe]::IsWindowVisible($w))) { $w }
    }
}
function Test-Hidden($h) {
    return ([ExProbe]::GetProp($h,'SpinAny.Veil') -ne 0 -and [ExProbe]::Opacity($h) -like '0/*')
}
function Assert-State($result,$label) {
    if (!$result) { throw "FAIL $label" }
    "PASS $label"
}
function Move-ToSample($x,$y,$expected) {
    if (!(Test-ExOwn) -or $spin.HasExited -or [ExProbe]::RootHit($x,$y) -ne $expected) {
        throw "Point $x,$y is not on the test window"
    }
    [ExProbe]::MoveActual($x,$y)
    Start-Sleep -Milliseconds 50
    $p=[ExProbe]::Cursor()
    if ($p.X -ne $x -or $p.Y -ne $y -or [ExProbe]::RootHit($x,$y) -ne $expected) {throw 'Pointer moved'}
    $script:lastOwnCursor=$p
}
function Start-Chord($active) {
    foreach ($key in 0x10,0x20,0x5B,0x5C) { if ([ExProbe]::Down($key)) { throw 'Existing user input' } }
    Set-ExMods 0xA2 0xA4 $active
    if ([ExProbe]::GetForegroundWindow() -ne $active -or ![ExProbe]::Down(0x11) -or ![ExProbe]::Down(0x12)) {
        throw 'Lost focus or modifiers'
    }
}
function Send-Click($h,[uint32]$down=2) {
    $p=[ExProbe]::Cursor()
    if ($p.X -ne $lastOwnCursor.X -or $p.Y -ne $lastOwnCursor.Y -or [ExProbe]::RootHit($p.X,$p.Y) -ne $h) {
        throw 'Lost sample point'
    }
    $script:ownUp=$down*2
    try { [ExProbe]::MouseInput($down,0); Start-Sleep -Milliseconds 36 }
    finally { [ExProbe]::MouseInput($ownUp,0); $script:ownUp=0 }
}
function Start-Projection($h,$x,$y,$delta) {
    Move-ToSample $x $y $h
    try {
        Start-Chord $h
        if ([ExProbe]::RootHit($x,$y) -ne $h) { throw 'Source is obscured' }
        [ExProbe]::MouseInput(0x800,$delta)
    } finally { Stop-ExMods }
    Wait-Ex { (Test-Hidden $h) -and [ExProbe]::RootHit($x,$y) -in @(Get-Planes) } 'zoom with global hook' 5500
}
function Test-Other {
    return ((Test-Hidden $map) -and [ExProbe]::IsWindowVisible($other) -and
        [ExProbe]::Similar([ExProbe]::Rect($other),$mapView,1))
}
function Wait-Layout($total,$visible,$label) {
    Wait-Ex { @(Get-Planes -All).Count -eq $total -and @(Get-Planes).Count -eq $visible } $label
    Start-Sleep -Milliseconds 260
    $positions=@(Get-Planes | ForEach-Object { [ExProbe]::Rect($_).ToString() } | Sort-Object -Unique)
    Assert-State ($positions.Count -eq $visible -and (Test-Hidden $target) -and (Test-Hidden $map)) "$label $visible/$total visible, both sources hidden, $positions"
}
$char=$null
$space=$false
try {
    if ($Stage) { Start-ExSpin "$PWD\build\SpinAny.exe" }
    else { Start-ExSpin }
    Start-ExFixture
    Enable-ExFixture
    if (![ExProbe]::SetWindowPos($target,-2,0,0,0,0,19)) {throw 'Cannot release Explorer topmost'}
    $initialStyle=[ExProbe]::Style($target,-20)
    Start-Sleep -Milliseconds 400
    $spin.Refresh()
    'Idle --tray WS={0:N1} MiB private={1:N1} MiB' -f ($spin.WorkingSet64/1MB),($spin.PrivateMemorySize64/1MB)
    Start-Projection $target $cx $cy -240
    Wait-Ex { Test-ExVeil } 'Explorer projection'
    $explorerView=[ExProbe]::Rect($plane)

    $char=Start-Process -FilePath "$env:windir\System32\charmap.exe" -WindowStyle Hidden -PassThru
    Wait-Ex { $script:map=Find-ExWindow '#32770' $char; $map -ne 0 } 'own charmap dialog' 8000
    [void][ExProbe]::ShowWindowAsync($map,9)
    Start-Sleep -Milliseconds 400
    $r=[ExProbe]::Rect($map)
    $area=[ExProbe+MONITORINFO]::new(); $area.size=40
    if (![ExProbe]::GetMonitorInfo([ExProbe]::MonitorFromWindow($target,2),[ref]$area)) { throw 'Missing monitor' }
    $left=$area.work.L+80
    if ($left+$r.W -gt $explorerView.L) { throw 'Need room for two separate windows' }
    if (![ExProbe]::SetWindowPos($map,-1,$left,$area.work.T+200,0,0,1)) { throw 'Could not position charmap' }
    [void][ExProbe]::SetForegroundWindow($map)
    Start-Sleep -Milliseconds 400
    $r=[ExProbe]::Frame($map)
    $mx=[int]($r.L+$r.W/2); $my=[int]($r.T+$r.H/2)
    if ([ExProbe]::GetForegroundWindow() -ne $map) {
        $y=$r.T+20
        if ([ExProbe]::NC($map,$mx,$y) -ne 2) { throw 'No safe charmap caption' }
        Move-ToSample $mx $y $map
        Send-Click $map
        Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $map } 'activate charmap'
    }
    if (![ExProbe]::SetWindowPos($map,-2,0,0,0,0,19)) {throw 'Cannot release charmap topmost'}
    $mapStyle=[ExProbe]::Style($map,-20)
    Start-Projection $map $mx $my -120
    $other=[ExProbe]::RootHit($mx,$my)
    $mapView=[ExProbe]::Rect($other)
    Assert-State ($other -ne $plane -and @(Get-Planes).Count -eq 2 -and (Test-ExVeil) -and
        [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1) -and
        [math]::Abs($mapView.W-$r.W/1.12) -lt 3 -and [math]::Abs($explorerView.W-$original.W/1.2544) -lt 3) "two independent zooms Explorer=$explorerView charmap=$mapView"

    Move-ToSample $cx $cy $plane
    try {
        Start-Chord $map
        $space=$true
        [ExProbe]::KeyInput(0x20,$false)
        Stop-ExMods
        Wait-Ex { ![ExProbe]::IsWindowVisible($plane) -and [ExProbe]::Opacity($target) -eq 'none' } 'native peek'
        Assert-State ((Test-Other) -and [ExProbe]::Style($target,-20) -eq $initialStyle -and
            [ExProbe]::RootHit($cx,$cy) -eq $target) 'Ctrl+Alt+Space shows only native Explorer while Space held'
        # Foreground activation can be restricted. Exercise a real caption
        # click on the revealed Explorer while only Space remains down.
        $pt=Find-ExCaptionPoint 2 -Native
        $x=$pt.X; $y=$pt.Y
        Move-ToSample $x $y $target
        if ([ExProbe]::NC([ExProbe]::Hit($x,$y),$x,$y) -ne 2) { throw 'No safe Explorer caption' }
        Send-Click $target
        Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $target } 'activate revealed Explorer'
    } finally {
        if ($space) { [ExProbe]::KeyInput(0x20,$true); $space=$false }
        Stop-ExMods
    }
    Wait-Ex { (Test-ExVeil) -and (Test-Other) } 'release Space'
    Assert-State ([ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1)) 'Explorer pose restored'
    Move-ToSample $cx $cy $plane
    try {
        Start-Chord $target
        Send-Click $plane 8
    } finally { Stop-ExMods }
    Wait-Ex { $script:popup=Find-ExWindow '#32768' $spin; $popup -ne 0 -and [ExProbe]::IsWindowVisible($popup) } 'Ctrl+Alt+right click popup'
    $item=[ExProbe]::MenuPoint($popup,20)
    Move-ToSample $item.X $item.Y $popup
    Send-Click $popup
    Wait-Flip 'menu flip to back'
    Start-Sleep -Milliseconds 850
    Assert-State ((Test-Other) -and [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1)) 'global popup and flip'
    Move-ToSample $cx $cy $plane
    Send-Click $plane
    Wait-Flip 'click back to flip'
    Start-Sleep -Milliseconds 850
    Assert-State ((Test-Other) -and [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1)) 'back click returns to front'

    # WM_COMMAND from here on. Command numbers follow src/ui/menu.h and src/scene/motion.h.
    Send-Ex $control 0x111 56
    Move-ToSample $mx $my $other
    Wait-Ex { [ExProbe]::Rect($plane).W -lt .92*$explorerView.W } 'sun tracks left pointer'
    Assert-State (Test-Other) "sun turns Explorer only, now $([ExProbe]::Rect($plane))"
    Send-Ex $control 0x111 57
    Wait-Ex { [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,2) } 'sun reset'
    Move-ToSample ($cx-60) $cy $plane
    Wait-Ex { [ExProbe]::Rect($plane).L -gt $explorerView.L+60 } 'shy moves away'
    Assert-State (Test-Other) "shy moves Explorer only, now $([ExProbe]::Rect($plane))"
    Move-ToSample $mx $my $other
    Wait-Ex { [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1) } 'shy returns'
    Send-Ex $control 0x111 50
    Send-Ex $control 0x111 29
    Wait-Layout 6 3 'cube'
    Send-Ex $control 0x111 30
    Wait-Layout 2 2 'fan'
    Assert-State (![ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,10) -and
        ![ExProbe]::Similar([ExProbe]::Rect($other),$mapView,10)) 'both moved into fan'
    # Only resize the Explorer created for this test. Its card must adopt
    # the live aspect ratio, and its neighbour should keep the same geometry.
    $raw=[ExProbe]::Rect($target)
    $fanExplorer=[ExProbe]::Rect($plane)
    $fanChar=[ExProbe]::Rect($other)
    if (!(Test-ExOwn) -or ![ExProbe]::SetWindowPos($target,0,$raw.L,$raw.T,$raw.W,($raw.H+180),20)) {
        throw 'Could not resize the Explorer fixture'
    }
    Wait-Ex { ![ExProbe]::Similar([ExProbe]::Rect($plane),$fanExplorer,12) } 'fan reacts to source resize'
    Assert-State ([ExProbe]::Similar([ExProbe]::Rect($other),$fanChar,1)) 'neighbour stable during fan resize'
    if (!(Test-ExOwn) -or ![ExProbe]::SetWindowPos($target,0,$raw.L,$raw.T,$raw.W,$raw.H,20)) {
        throw 'Could not restore the Explorer fixture'
    }
    Wait-Ex { [ExProbe]::Similar([ExProbe]::Rect($plane),$fanExplorer,1) } 'fan card restores original aspect'
    Send-Ex $control 0x111 31
    Wait-Ex { (Test-Other) -and [ExProbe]::Similar([ExProbe]::Rect($plane),$explorerView,1) } 'detach'
    Wait-Layout 2 2 'independent positions restored'
    # Overlap two ordinary (non-topmost) views. Click an exposed part, then
    # check both keyboard focus and the actual hit at the shared position.
    $dx=$explorerView.L+110-$mapView.R
    $dy=$cy-$my
    Move-ToSample $mx $my $other
    try {
        Start-Chord $target
        if ([ExProbe]::RootHit($mx,$my) -ne $other) {throw 'Lost charmap'}
        $script:ownUp=64
        [ExProbe]::MouseInput(32,0)
        Start-Sleep -Milliseconds 70
        [ExProbe]::MoveActual(($mx+$dx),($my+$dy))
        Start-Sleep -Milliseconds 70
    } finally {
        if ($ownUp) { [ExProbe]::MouseInput($ownUp,0);$script:ownUp=0 }
        Stop-ExMods
    }
    $lastOwnCursor=[ExProbe]::Cursor()
    $sharedX=$explorerView.L+50
    Wait-Ex { [ExProbe]::Rect($other).R -eq $explorerView.L+110 } 'middle drag moves charmap'
    $mapView=[ExProbe]::Rect($other)
    Move-ToSample ($mx+$dx) ($my+$dy) $other
    Send-Click $other
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $map -and [ExProbe]::RootHit($sharedX,$cy) -eq $other } 'click raises moved charmap'
    Move-ToSample $cx $cy $plane
    Send-Click $plane
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $target -and [ExProbe]::RootHit($sharedX,$cy) -eq $plane } 'click raises Explorer over charmap'
    Move-ToSample ($mx+$dx) ($my+$dy) $other
    Send-Click $other
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $map -and [ExProbe]::RootHit($sharedX,$cy) -eq $other } 'click raises charmap over Explorer'

    # Browsing from the guide must not reorder either overlapping projection.
    $menuOrder=(Get-Planes) -join ','
    Send-Ex $control 0x111 13
    Wait-Ex {
        $script:guide=Find-ExWindow 'SpinAny.Help' $spin
        $guide -and [ExProbe]::GetForegroundWindow() -eq $guide
    } 'guide takes focus'
    Send-Ex $control 0x111 14
    Wait-Ex {
        $script:popup=Find-ExWindow '#32768' $spin
        $popup -and [ExProbe]::IsWindowVisible($popup)
    } 'guide opens the menu'
    Assert-State ([ExProbe]::SubmenuChecked($popup,1001)) 'action menu starts on CharMap'
    $viewPicker=[ExProbe]::MenuPoint($popup,1000,$true)
    Move-ToSample $viewPicker.X $viewPicker.Y $popup
    Wait-Ex {
        $script:picker=[ExProbe]::Top() | Where-Object {
            $_ -ne $popup -and [ExProbe]::Class($_) -eq '#32768' -and
            [ExProbe]::Pid($_) -eq $spin.Id -and [ExProbe]::IsWindowVisible($_)
        } | Select-Object -First 1
        $picker -ne $null
    } 'view picker submenu opens'
    $pickExplorer=[ExProbe]::MenuPoint($picker,1000)
    Move-ToSample $pickExplorer.X $pickExplorer.Y $picker
    Send-Click $picker
    Wait-Ex {
        $script:popup=Find-ExWindow '#32768' $spin
        $popup -and [ExProbe]::IsWindowVisible($popup) -and [ExProbe]::SubmenuChecked($popup,1000)
    } 'action menu reopens for Explorer'
    Assert-State ([ExProbe]::GetForegroundWindow() -eq $control -and
        ((Get-Planes) -join ',') -eq $menuOrder) 'browsing another view preserves layer order'
    [ExProbe]::KeyInput(0x1B,$false)
    [ExProbe]::KeyInput(0x1B,$true)
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $guide } 'Escape returns focus to the guide'
    Send-Ex $guide 16
    Wait-Ex { ![ExProbe]::IsWindow($guide) } 'close guide'
    Move-ToSample ($mx+$dx) ($my+$dy) $other
    Send-Click $other
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $map } 'return to charmap'

    # Keep CharMap foreground and scroll the exposed Explorer projection. The
    # zoom should change only its geometry, without activating or reordering it.
    $wheelBase=[ExProbe]::Rect($plane)
    $wheelOrder=(Get-Planes) -join ','
    foreach ($delta in -120,120) {
        Move-ToSample $cx $cy $plane
        try {
            Start-Chord $map
            $p=[ExProbe]::Cursor()
            if ($p.X -ne $cx -or $p.Y -ne $cy -or [ExProbe]::RootHit($cx,$cy) -ne $plane) { throw 'Lost Explorer wheel point' }
            [ExProbe]::MouseInput(0x800,$delta)
        } finally { Stop-ExMods }
        if ($delta -lt 0) {
            Wait-Ex { [math]::Abs([ExProbe]::Rect($plane).W-$wheelBase.W/1.12) -lt 3 } 'background Explorer wheel zoom'
        } else {
            Wait-Ex { [ExProbe]::Similar([ExProbe]::Rect($plane),$wheelBase,1) } 'restore Explorer wheel zoom step'
        }
        Assert-State ([ExProbe]::GetForegroundWindow() -eq $map -and ((Get-Planes) -join ',') -eq $wheelOrder -and
            [ExProbe]::RootHit($sharedX,$cy) -eq $other -and (Test-Other)) "wheel $delta preserves foreground and overlapping plane order"
    }
    Move-ToSample $cx $cy $plane
    Send-Click $plane
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $target -and [ExProbe]::RootHit($sharedX,$cy) -eq $plane } 'click returns to Explorer'
    Assert-State (Test-Other) 'overlapping views follow clicks in both directions'
    Send-Ex $control 0x111 10
    Wait-Ex { (Test-ExRestore) -and (Test-Other) } 'restore Explorer only'
    Send-Ex $control 0x111 12
    Wait-Ex { [ExProbe]::GetProp($map,'SpinAny.Veil') -eq 0 -and @(Get-Planes).Count -eq 0 } 'restore charmap'
    Assert-State ([ExProbe]::Opacity($map) -eq 'none' -and [ExProbe]::Style($map,-20) -eq $mapStyle -and
        [ExProbe]::Similar([ExProbe]::Frame($map),$r,1) -and [ExProbe]::Similar([ExProbe]::Frame($target),$original,1) -and
        [ExProbe]::Opacity($target) -eq 'none') 'both source styles, opacity and positions restored'
} finally {
    try {
        if ($space) { [ExProbe]::KeyInput(0x20,$true) }
        if ($spin -and !$spin.HasExited -and $control) { Send-Ex $control 0x1f }
        Stop-ExFixture
    } finally {
        try {
            if ($char -and !$char.HasExited -and $map -and [ExProbe]::Pid($map) -eq $char.Id) {
                Send-Ex $map 16
                if (!$char.WaitForExit(4000)) { throw 'Test charmap did not close' }
            }
        } finally { Restore-ExDesktop }
    }
}
Assert-State (!(Get-Process SpinAny -ErrorAction SilentlyContinue)) 'no controller or guard remains'
