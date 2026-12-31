# Run on an idle desktop with a disposable local Chrome app and a separate profile.
param([switch]$Stage,[switch]$WheelOnly)
. "$PSScriptRoot\ExplorerProbeBase.ps1"
$sample=$null
$folderPath=Join-Path ([IO.Path]::GetTempPath()) ('SpinAny-Chrome-'+[guid]::NewGuid().ToString('N'))
$dir=New-Item -Path $folderPath -ItemType Directory
$testPage=Join-Path $folderPath 'test.html'
@'
<!doctype html><meta charset="utf-8"><title>SpinAnyTest 0/0/0</title>
<style>body{margin:0}button,input{position:absolute;top:0;height:100%;width:50%;font:24px system-ui}input{left:50%}button{background:#3acb61}</style>
<button>SpinAny test</button><input placeholder="test">
<script>
let click=0, wheel=0, drag=0, start, wheelTarget='';
function report(){document.title='SpinAnyTest '+[click,wheel,drag].join('/')+' '+document.querySelector('input').value+' | wheel:'+wheelTarget}
document.querySelector('button').onclick=()=>{click++;report()};
document.onwheel=e=>{wheel++;wheelTarget=e.target.tagName;report()};
document.onmousedown=e=>start=e.clientX;
document.onmouseup=e=>{if(Math.abs(e.clientX-start)>10){drag++;report()}};
document.oninput=report;
</script>
'@ | Set-Content -LiteralPath $testPage -Encoding UTF8
function Point-InView([int]$x,[int]$y,$expected) {
    if ($sample.HasExited -or $spin.HasExited -or [ExProbe]::RootHit($x,$y) -ne $expected) { throw "Obscured at $x,$y : $([ExProbe]::Class([ExProbe]::RootHit($x,$y))) expected $expected" }
    [ExProbe]::MoveActual($x,$y)
    Start-Sleep -Milliseconds 55
    $pos=[ExProbe]::Cursor()
    if($pos.X -ne $x -or $pos.Y -ne $y) { throw 'Pointer moved' }
    $script:lastOwnCursor=$pos
}
function Click-View($h,[int]$x,[int]$y) {
    Point-InView $x $y $h
    if([ExProbe]::RootHit($x,$y) -ne $h -or [ExProbe]::Down(1) -or [ExProbe]::Down(2) -or [ExProbe]::Down(0x12) -or [ExProbe]::Down(0x11)) {throw 'Lost point or modifiers down'}
    [ExProbe]::MouseInput(2,0)
    try {Start-Sleep -Milliseconds 45} finally { [ExProbe]::MouseInput(4,0) }
    Start-Sleep -Milliseconds 180
}

function Check-Click($x,$y,$view=$plane) {
    $before=[ExProbe]::Title($source)
    if ($before -notmatch 'SpinAnyTest (\d+)/') { throw 'Not the test page' }
    $expected=[int]$Matches[1]+1
    Click-View $view $x $y
    Wait-Ex { [ExProbe]::Title($source) -like "*SpinAnyTest $expected/*" } "click at $x,$y on $view"
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $source } 'foreground activation'
    "PASS $([ExProbe]::Title($source)) at $x,$y on $view"
}
function Set-Mode($id) {
    Send-Ex $control 0x111 $id
    Start-Sleep -Milliseconds 735
    "mode $id rect=$([ExProbe]::Rect($plane))"
}
function Test-MirroredWheel($viewX,$viewY,$nativeX,$nativeY) {
    $sourceRect=[ExProbe]::Rect($source)
    $sourceStyle=[ExProbe]::Style($source,-20)
    $sourceOpacity=[ExProbe]::Opacity($source)
    $planeRect=[ExProbe]::Rect($plane)
    $planeStyle=[ExProbe]::Style($plane,-20)
    $styleMask=0x8
    if (($sourceStyle -band $styleMask) -or $sourceOpacity -notlike '0/*') {
        throw 'Chrome must be a veiled, non-topmost window for the wheel test'
    }
    Point-InView $viewX $viewY $plane
    if ([ExProbe]::GetForegroundWindow() -ne $source) {throw 'Chrome is not active for the wheel baseline'}
    [ExProbe]::MouseInput(0x800,120)
    Wait-Ex { [ExProbe]::Title($source) -like '*SpinAnyTest */1/0 *| wheel:BUTTON*' } 'uncovered mirrored wheel hits Chrome button'
    'PASS uncovered mirrored wheel hits Chrome button'
    $cover=[ExProbe+Cover]::new(($nativeX-64),($nativeY-58),128,116)
    try {
        $h=$cover.Window
        $coverStyle=[ExProbe]::Style($h,-20)
        $coverRect=[ExProbe]::Rect($h)
        if ($coverStyle -band $styleMask) {throw 'Wheel fixture must be non-topmost'}
        Wait-Ex { [ExProbe]::RootHit($nativeX,$nativeY) -eq $h } 'wheel fixture covers Chrome mapped point'
        Point-InView $viewX $viewY $plane
        $stack=[ExProbe]::Top()
        $coverIndex=[array]::IndexOf($stack,$h)
        $chromeIndex=[array]::IndexOf($stack,$source)
        if ($coverIndex -lt 0 -or $chromeIndex -le $coverIndex -or
            [ExProbe]::GetWindow($h,3) -ne $cover.Anchor -or
            ([ExProbe]::Style($cover.Anchor,-20) -band $styleMask) -or [ExProbe]::IsWindowVisible($cover.Anchor) -or
            [ExProbe]::GetForegroundWindow() -ne $source -or
            [ExProbe]::RootHit($nativeX,$nativeY) -ne $h -or [ExProbe]::RootHit($viewX,$viewY) -ne $plane) {
            throw 'Wheel precondition failed: Chrome must be active with only its mapped point covered'
        }
        [ExProbe]::MouseInput(0x800,120)
        Wait-Ex { [ExProbe]::Title($source) -like '*SpinAnyTest */2/0 *| wheel:BUTTON*' } 'covered mirrored wheel hits Chrome button'
        Wait-Ex {
            $stack=[ExProbe]::Top()
            $coverIndex=[array]::IndexOf($stack,$h)
            [ExProbe]::GetForegroundWindow() -eq $source -and
                [ExProbe]::RootHit($nativeX,$nativeY) -eq $h -and [ExProbe]::RootHit($viewX,$viewY) -eq $plane -and
                $coverIndex -ge 0 -and [array]::IndexOf($stack,$source) -gt $coverIndex -and
                [ExProbe]::GetWindow($h,3) -eq $cover.Anchor -and
                [ExProbe]::IsWindowVisible($h) -and [ExProbe]::Style($h,-20) -eq $coverStyle -and
                [ExProbe]::Similar([ExProbe]::Rect($h),$coverRect,0) -and
                [ExProbe]::Style($source,-20) -eq $sourceStyle -and [ExProbe]::Opacity($source) -eq $sourceOpacity -and
                [ExProbe]::Similar([ExProbe]::Rect($source),$sourceRect,0) -and
                [ExProbe]::Style($plane,-20) -eq $planeStyle -and [ExProbe]::Similar([ExProbe]::Rect($plane),$planeRect,0)
        } 'covered wheel restores window geometry, styles, Chrome focus and its occlusion'
        'PASS covered mirrored wheel hits Chrome button and restores window geometry, styles, Chrome focus and its occlusion'
    } finally { $cover.Dispose() }
}
function Confirm-Restored {
    Send-Ex $control 0x111 12
    Wait-Ex { [ExProbe]::GetProp($source,'SpinAny.Veil') -eq 0 -and ![ExProbe]::IsWindowVisible($plane) } 'normal restore'
    if ([ExProbe]::Style($source,-20) -band 0x80020) {throw 'Chrome styles not restored'}
    'PASS original Chrome window restored'
}
function Test-Drag([uint32]$down,[int]$step) {
    Point-InView $cx $cy $plane
    $before=[ExProbe]::Rect($plane)
    $matched=0
    try {
        Set-ExMods 0xA2 0xA4 $source
        if ([ExProbe]::RootHit($cx,$cy) -ne $plane) {throw 'Lost view before drag'}
        [ExProbe]::MouseInput($down,0)
        try {
            Start-Sleep -Milliseconds 45
            foreach ($i in 1..12) {
                if ([ExProbe]::GetForegroundWindow() -ne $source) {throw 'Lost focus during drag'}
                $x=$cx+$step*$i
                [ExProbe]::MoveActual($x,$cy)
                Start-Sleep -Milliseconds 16
                $pos=[ExProbe]::Cursor()
                if ($pos.X -ne $x -or $pos.Y -ne $cy) {throw 'Pointer moved'}
                $script:lastOwnCursor=$pos
                if ([ExProbe]::Rect($plane).L -eq $before.L+$step*$i) {++$matched}
            }
        } finally { [ExProbe]::MouseInput(($down*2),0) }
    } finally { Stop-ExMods }
    Start-Sleep -Milliseconds 75
    $a=[ExProbe]::Rect($plane)
    if ($down -eq 32) {
        if ($a.L -ne $before.L+12*$step -or $a.T -ne $before.T -or !$matched) {throw "Move did not track pointer ($matched/12)"}
        "PASS middle drag on mirror $matched/12 intermediate positions matched, exact final point"
    } else {
        Start-Sleep -Milliseconds 130
        $b=[ExProbe]::Rect($plane)
        Start-Sleep -Milliseconds 170
        $c=[ExProbe]::Rect($plane)
        if ([ExProbe]::Similar($a,$b,5) -and [ExProbe]::Similar($b,$c,5)) {throw 'No rotation after release'}
        "PASS inertia after release $a -> $b -> $c"
    }
}
try {
    if ($Stage) { Start-ExSpin "$PWD\build\SpinAny.exe" }
    else { Start-ExSpin }
    $arg='--user-data-dir="'+$dir.FullName+'" --no-first-run --no-default-browser-check --disable-background-mode --disable-extensions --disable-background-networking --disable-sync --no-service-autorun --app="'+([uri]$testPage).AbsoluteUri+'"'
    $sample=Start-Process -FilePath "$env:ProgramFiles\Google\Chrome\Application\chrome.exe" -ArgumentList $arg -WindowStyle Hidden -PassThru
    Wait-Ex { $script:source=Find-ExWindow 'Chrome_WidgetWin_1' $sample; $source -ne 0 -and [ExProbe]::Title($source) -like '*SpinAnyTest*' } 'sample' 14000
    [void][ExProbe]::ShowWindowAsync($source,9)
    Start-Sleep -Milliseconds 500
    $m=[ExProbe+MONITORINFO]::new(); $m.size=40
    if (![ExProbe]::GetMonitorInfo([ExProbe]::MonitorFromWindow($source,2),[ref]$m)) {throw 'Could not query Chrome monitor'}
    $w=[int][math]::Min(960,$m.work.W*.65); $height=[int][math]::Min(710,$m.work.H*.62)
    $x=[int]($m.work.L+($m.work.W-$w)*.8); $y=[int]($m.work.T+($m.work.H-$height)*.35)
    if (![ExProbe]::SetWindowPos($source,-1,$x,$y,$w,$height,16)) {throw 'Could not position test Chrome'}
    Start-Sleep -Milliseconds 500
    $r=[ExProbe]::Frame($source)
    $cx=[int]($r.L+$r.W/2); $cy=[int]($r.T+$r.H/2)
    $leftX=[int]($r.L+$r.W*.25); $rightX=[int]($r.L+$r.W*.75)
    "Chrome frame $r raw=$([ExProbe]::Rect($source))"
    [ExProbe]::Children($source) | ForEach-Object { "child $([ExProbe]::Class($_)) $([ExProbe]::Rect($_)) ex=$([ExProbe]::Style($_,-20)) hit=$([ExProbe]::NC($_,$cx,$cy))" }
    Start-Sleep -Milliseconds 850
    Check-Click $leftX $cy $source
    if (![ExProbe]::SetWindowPos($source,-2,0,0,0,0,19)) {throw "Cannot release topmost"}
    Start-Sleep -Milliseconds 130
    Point-InView $cx $cy $source
    try {
        Set-ExMods 0xA2 0xA4 $source
        if ([ExProbe]::RootHit($cx,$cy) -ne $source) {throw 'Lost sample'}
        [ExProbe]::MouseInput(8,0)
        try {Start-Sleep -Milliseconds 40} finally { [ExProbe]::MouseInput(16,0) }
    } finally { Stop-ExMods }
    Wait-Ex {$script:popup=Find-ExWindow '#32768' $spin; $popup -ne 0 -and [ExProbe]::IsWindowVisible($popup) } 'menu' 5500
    $pt=[ExProbe]::MenuPoint($popup,32)
    Click-View $popup $pt.X $pt.Y
    "after menu fg=$([ExProbe]::Class([ExProbe]::GetForegroundWindow())) plane=$([ExProbe]::Rect($plane))"
    Wait-Ex { [ExProbe]::GetForegroundWindow() -eq $source } 'menu returns focus to Chrome'
    Check-Click $leftX $cy
    if (!$WheelOnly) {
        Set-Mode 21
        Test-Drag 8 7
        Set-Mode 32
    }
    Set-Mode 22
    Check-Click $rightX $cy
    Test-MirroredWheel $rightX $cy $leftX $cy
    if ($WheelOnly) { Confirm-Restored; return }
    Click-View $plane $leftX $cy
    if ([ExProbe]::GetForegroundWindow() -ne $source) {throw 'Chrome lost focus'}
    [ExProbe]::KeyInput(0x37,$false)
    [ExProbe]::KeyInput(0x37,$true)
    Wait-Ex { [ExProbe]::Title($source) -like '*SpinAnyTest */2/0 7*' } 'typing in mirrored edit'
    Test-Drag 32 -10
    Check-Click ($cx+100) $cy
    Set-Mode 32
    Set-Mode 22
    Set-Mode 52
    Check-Click $leftX $cy
    Set-Mode 51
    $p=[ExProbe]::Rect($plane)
    Point-InView ($p.L+$p.W/2) ($p.T+$p.H/2) $plane
    Wait-Ex { ![ExProbe]::IsWindowVisible($plane) -and [ExProbe]::Opacity($source) -eq 'none' } 'hover reveals native Chrome'
    Check-Click ($r.L+$r.W*.28) ($r.T+$r.H*.55) $source
    [ExProbe]::Warp(($r.L-65),$cy)
    $script:lastOwnCursor=[ExProbe]::Cursor()
    Wait-Ex { [ExProbe]::IsWindowVisible($plane) -and [ExProbe]::Opacity($source) -like '0/*' } 'leave returns to card'
    Start-Sleep -Milliseconds 260
    foreach ($id in 53,54,55,56,57) {
        Set-Mode 32
        if ($id -eq 57) {Point-InView ($r.L+$r.W*.11) ($r.T+$r.H*.16) $plane}
        else {Point-InView $leftX $cy $plane}
        Set-Mode $id
        $p=[ExProbe]::Rect($plane)
        if ($id -eq 53) {
            # With the pin left of center the page swings clockwise. Its
            # button half settles above the center of the projected window.
            Start-Sleep -Milliseconds 1700
            $p=[ExProbe]::Rect($plane)
            Check-Click ($p.L+$p.W*.5) ($p.T+$p.H*.35)
        } elseif ($id -eq 57) {
            Start-Sleep -Milliseconds 320
            $sampleX=$r.L+$r.W*.11; $sampleY=$r.T+$r.H*.16
            Point-InView $sampleX $sampleY $plane
            Start-Sleep -Milliseconds 850
            Check-Click $sampleX $sampleY
        } else {Check-Click ($p.L+$p.W*.32) ($p.T+$p.H*.55)}
    }
    Set-Mode 32
    Set-Mode 24
    Check-Click $leftX $cy
    Set-Mode 29
    $faces=@([ExProbe]::Top() | Where-Object { [ExProbe]::Pid($_) -eq $spin.Id -and [ExProbe]::Class($_) -eq 'SpinAny.Plane' -and [ExProbe]::IsWindowVisible($_) })
    if ($faces.Count -ne 3) {throw 'cube missing faces'}
    $front=$faces | Sort-Object { $box=[ExProbe]::Rect($_); $box.W*$box.H } -Descending | Select-Object -First 1
    $p=[ExProbe]::Rect($front)
    Check-Click ($p.L+$p.W*.35) ($p.T+$p.H*.52) $front
    $x=[int]($p.L+$p.W*.35); $y=[int]($p.T+$p.H*.52)
    Point-InView $x $y $front
    try {
        Set-ExMods 0xA2 0xA4 $source
        if ([ExProbe]::RootHit($x,$y) -ne $front) {throw 'Lost cube'}
        [ExProbe]::MouseInput(8,0)
        try {
            foreach($i in 1..12) {
                [ExProbe]::MoveActual(($x+10*$i),$y)
                Start-Sleep -Milliseconds 16
            }
        } finally { [ExProbe]::MouseInput(16,0) }
    } finally {Stop-ExMods}
    $lastOwnCursor=[ExProbe]::Cursor()
    Wait-Ex { ![ExProbe]::Similar([ExProbe]::Rect($front),$p,50) } 'global right drag rotates cube'
    "PASS cube rotated $p -> $([ExProbe]::Rect($front))"
    Set-Mode 31
    Check-Click $leftX $cy
    Confirm-Restored
} finally {
    try {
        Stop-ExMods
        if($sample -and !$sample.HasExited -and $source -and [ExProbe]::Pid($source) -eq $sample.Id){
            if ($popup -and [ExProbe]::IsWindowVisible($popup)) {Send-Ex $control 0x1f}
            Send-Ex $source 16
            if (!$sample.WaitForExit(5500) -and !$sample.MainWindowHandle) {
                $sample.Refresh()
                if (!$sample.MainWindowHandle -and !$sample.HasExited) { $sample.Kill(); [void]$sample.WaitForExit(4000) }
            }
        }
        Stop-ExFixture
    } finally {
        Restore-ExDesktop
        if ((!$sample -or $sample.HasExited) -and $dir.FullName -eq $folderPath -and
             (Resolve-Path -LiteralPath $folderPath).Path -eq $folderPath -and !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Remove-Item -LiteralPath $folderPath -Recurse -Force
        }
    }
}
