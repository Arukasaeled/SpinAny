$ErrorActionPreference='Stop'
Add-Type -Path "$PSScriptRoot\ExplorerProbe.cs"
function Find-ExWindow($class,$process) {
    foreach ($wnd in [ExProbe]::Top()) { if ([ExProbe]::Class($wnd) -eq $class -and [ExProbe]::Pid($wnd) -eq $process.Id) {return $wnd} }
    return [IntPtr]::Zero
}
function Wait-Ex($test,[string]$label,[int]$ms=4100) {
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do {if (& $test) {return}; Start-Sleep -Milliseconds 40} while ($watch.ElapsedMilliseconds -lt $ms)
    throw "Timed out: $label"
}
function Send-Ex($wnd,[uint32]$msg,[IntPtr]$wp=0,[IntPtr]$lp=0) {
    if (!$wnd -or ![ExProbe]::PostMessage($wnd,$msg,$wp,$lp)) {throw "Could not send $msg to test HWND"}
}
function Start-ExSpin([string]$exe="$PWD\SpinAny.exe") {
    if ([ExProbe]::FindWindow('SpinAny.Controller',$null) -ne 0 -or (Get-Process -Name SpinAny -ErrorAction SilentlyContinue)) {throw 'An existing SpinAny instance is running'}
    $script:spin=Start-Process -FilePath $exe -ArgumentList '--tray' -WindowStyle Hidden -PassThru
    Wait-Ex {
        $script:control=Find-ExWindow 'SpinAny.Controller' $spin
        $script:plane=Find-ExWindow 'SpinAny.Plane' $spin
        $control -ne 0 -and $plane -ne 0
    } 'own SpinAny controller and plane'
    "Test SpinAny PID=$($spin.Id) control=$control plane=$plane"
}
function Start-ExFixture {
    if (!(Test-Path -LiteralPath "$PWD\build.ps1" -PathType Leaf)) { throw "Run from the project directory." }
    [void](New-Item -Path "$PWD\build" -ItemType Directory -Force)
    $script:folderName='SpinAny-test-'+([guid]::NewGuid().ToString('N').Substring(0,10))
    $script:folder=New-Item -Path "$PWD\build\$folderName" -ItemType Directory
    $script:created=@()
    foreach ($idx in 1..75) {
        $script:created += New-Item -Path (Join-Path $folder.FullName ('SpinAny-sample-{0:d3}.txt' -f $idx)) -ItemType File
    }
    $script:prior=([ExProbe]::Top())
    Start-Process -FilePath "$env:windir\explorer.exe" -ArgumentList ('/n,"'+$folder.FullName+'"') -WindowStyle Hidden
    Wait-Ex {
        $script:target=[IntPtr]::Zero
        foreach ($w in [ExProbe]::Top()) {
            if ($w -notin $prior -and [ExProbe]::Class($w) -eq 'CabinetWClass' -and [ExProbe]::Title($w) -like "*$folderName*") {$script:target=$w;break}
        }
        $target -ne 0
    } 'new Explorer for unique folder' 10000
    $script:targetPid=[ExProbe]::Pid($target)
    [void][ExProbe]::ShowWindowAsync($target,9)
    Start-Sleep -Milliseconds 300
    $m=[ExProbe+MONITORINFO]::new();$m.size=40
    if(![ExProbe]::GetMonitorInfo([ExProbe]::MonitorFromWindow($target,2),[ref]$m)){throw 'Could not query fixture monitor'}
    $w=[int][math]::Min(940,$m.work.W-220);$h=[int][math]::Min(715,$m.work.H-220)
    $x=$m.work.R-$w-200;$y=$m.work.T+315
    if(![ExProbe]::SetWindowPos($target,-1,$x,$y,$w,$h,0x10)){throw 'Could not position test Explorer'}
    Wait-Ex { [ExProbe]::IsWindowVisible($target) -and [ExProbe]::Rect($target).L -eq $x } 'shown and positioned sample'
    Start-Sleep -Milliseconds 950
    $script:initialStyle=[ExProbe]::Style($target,-20)
    $script:original=[ExProbe]::Frame($target)
    $script:cx=[int](($original.L+$original.R)/2)
    $script:cy=[int](($original.T+$original.B)/2)
    "Test Explorer $target PID=$targetPid dpi=$([ExProbe]::GetDpiForWindow($target)) style=$initialStyle frame=$original Win32rect=$([ExProbe]::Rect($target)) client=$([ExProbe]::Client($target)), root-at-center=$([ExProbe]::RootHit($cx,$cy))"
}
function Find-ExCaptionPoint([int]$code,[switch]$Native) {
    if (!(Test-ExOwn)) { throw 'Missing Explorer fixture' }
    $bar=[ExProbe]::Children($target) | Where-Object { [ExProbe]::Class($_) -eq 'TITLE_BAR_SCAFFOLDING_WINDOW_CLASS' -and [ExProbe]::IsWindowVisible($_) } | Select-Object -First 1
    if (!$bar) {throw 'No sample caption'}
    $r=[ExProbe]::Rect($bar)
    $y=[int]($r.T+$r.H/2)
    # Tabs, DPI and the maximized state can all change the usable caption.
    # Keep a margin for rounding when mapping a scaled/rotated pixel back.
    for ($x=$r.R-10; $x -gt $r.L+8; $x-=10) {
        $hit=[ExProbe]::NC($bar,$x,$y)
        if ($hit -eq -999) {
            Start-Sleep -Milliseconds 120
            $hit=[ExProbe]::NC($bar,$x,$y)
        }
        if ($hit -eq -999) { throw 'Explorer did not answer WM_NCHITTEST' }
        if ($hit -ne $code -or [ExProbe]::NC($bar,($x-6),$y) -ne $code -or [ExProbe]::NC($bar,($x+6),$y) -ne $code) {continue}
        if ($Native -and [ExProbe]::Hit($x,$y) -ne $bar) {continue}
        return [ExProbe+POINT]::new($x,$y)
    }
    throw "No safe Explorer caption hit $code in $r"
}
function Enable-ExFixture {
    if (!(Test-ExOwn)) {throw 'No sample to activate'}
    [void][ExProbe]::SetForegroundWindow($target)
    Start-Sleep -Milliseconds 75
    if ([ExProbe]::GetForegroundWindow() -ne $target) {
        if ([ExProbe]::IsWindowVisible($plane)) {throw 'Cannot activate while projected'}
        $point=Find-ExCaptionPoint 2 -Native
        $xx=$point.X
        $yy=$point.Y
        Set-ExCursor $xx $yy $target
        $script:lastOwnCursor=[ExProbe]::Cursor()
        Confirm-ExPoint $xx $yy $target
        [ExProbe]::MouseInput(2,0);[ExProbe]::MouseInput(4,0)
        Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $target } 'activate own Explorer'
    }
    $script:initialStyle=[ExProbe]::Style($target,-20)
}
function Test-ExOwn {
    return ($target -and $target -notin $prior -and [ExProbe]::IsWindow($target) -and [ExProbe]::Pid($target) -eq $targetPid -and [ExProbe]::Class($target) -eq 'CabinetWClass')
}
function Test-ExVeil {return ((Test-ExOwn) -and [ExProbe]::GetProp($target,'SpinAny.Veil') -ne 0 -and [ExProbe]::IsWindowVisible($plane) -and [ExProbe]::Opacity($target) -like '0/*')}
function Test-ExRestore {return ((Test-ExOwn) -and [ExProbe]::GetProp($target,'SpinAny.Veil') -eq 0 -and ![ExProbe]::IsWindowVisible($plane) -and [ExProbe]::Style($target,-20) -eq $initialStyle)}
function Confirm-ExPoint($x,$y,$root) {
    $r=[ExProbe]::RootHit($x,$y)
    if($r -ne $root -or ($r -ne $plane -and $r -ne $target) -or !(Test-ExOwn)){throw "Point $x,$y hits $r instead of own test window $root"}
}
function Set-ExCursor($x,$y,$root) {
    Confirm-ExPoint $x $y $root
    [ExProbe]::Warp($x,$y)
    Start-Sleep -Milliseconds 24
}
function Set-ExMods([uint16]$ctrl,[uint16]$alt,$active=$target) {
    if ([ExProbe]::GetForegroundWindow() -ne $active) { throw 'Do not send modifiers to another program' }
    if (([ExProbe]::Down(0x11)) -or ([ExProbe]::Down(0x12)) -or ([ExProbe]::Down(1)) -or ([ExProbe]::Down(2)) -or ([ExProbe]::Down(4))) {throw 'Existing input is down'}
    $script:ownCtrl=$ctrl;[ExProbe]::KeyInput($ctrl,$false)
    $script:ownAlt=$alt;[ExProbe]::KeyInput($alt,$false)
    Start-Sleep -Milliseconds 45
    "Chords: Ctrl=$([ExProbe]::Down(0x11)) Alt=$([ExProbe]::Down(0x12)) RAlt=$([ExProbe]::Down(0xA5))"
}
function Stop-ExMods {
    if($script:ownAlt){[ExProbe]::KeyInput($script:ownAlt,$true);$script:ownAlt=0}
    if($script:ownCtrl){[ExProbe]::KeyInput($script:ownCtrl,$true);$script:ownCtrl=0}
}
function Stop-ExFixture {
    Stop-ExMods
    if($script:ownUp){[ExProbe]::MouseInput($script:ownUp,0);$script:ownUp=0}
    if ($spin -and !$spin.HasExited) {
        $script:control=Find-ExWindow 'SpinAny.Controller' $spin
        if ($control -ne 0) { Send-Ex $control 16 }
        if (!$spin.WaitForExit(2200)) {
            $script:control=Find-ExWindow 'SpinAny.Controller' $spin
            if ($control -ne 0) { Send-Ex $control 16 }
            if (!$spin.WaitForExit(3000)) {Write-Warning "Owned SpinAny $($spin.Id) did not exit"}
        }
    }
    if(Test-ExOwn) {
        Send-Ex $target 16
        Wait-Ex { ![ExProbe]::IsWindow($target) } 'close own Explorer window' 4000
    }
    if($folder) {
        foreach ($entry in $created) {if(Test-Path -LiteralPath $entry.FullName){Remove-Item -LiteralPath $entry.FullName}}
        if((Test-Path -LiteralPath $folder.FullName) -and !(Get-ChildItem -LiteralPath $folder.FullName -Force)) {Remove-Item -LiteralPath $folder.FullName}
    }
}
function Restore-ExDesktop {
    if ([ExProbe]::IsWindow($priorFg) -and [ExProbe]::GetForegroundWindow() -ne $priorFg) { [void][ExProbe]::SetForegroundWindow($priorFg) }
    $here=[ExProbe]::Cursor()
    if ($lastOwnCursor -and $here.X -eq $lastOwnCursor.X -and $here.Y -eq $lastOwnCursor.Y) {[ExProbe]::Warp($priorCursor.X,$priorCursor.Y)}
    [void][ExProbe]::SetThreadDpiAwarenessContext($prevAw)
}
$prevAw=[ExProbe]::SetThreadDpiAwarenessContext(-4)
$priorFg=[ExProbe]::GetForegroundWindow()
$priorCursor=[ExProbe]::Cursor()
$script:spin=$script:control=$script:plane=$script:folder=$script:target=$null
$script:ownAlt=$script:ownCtrl=$script:ownUp=0
