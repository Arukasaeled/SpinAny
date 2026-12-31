param([switch]$CaptionOnly,[switch]$SkipClose)
. "$PSScriptRoot\ExplorerProbeBase.ps1"
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, WindowsBase
function Assert-Ex($truth,[string]$label) {
    if (!$truth) {throw "FAIL $label"}
    "PASS $label"
}
function Check-ExState {
    if (!(Test-ExOwn) -or [ExProbe]::GetForegroundWindow() -ne $target -or [ExProbe]::Pid($plane) -ne $spin.Id -or $spin.HasExited) {throw 'Test Explorer is no longer the active fixture'}
}
function Move-ExActual($p,$root) {
    Check-ExState
    Confirm-ExPoint $p.X $p.Y $root
    [ExProbe]::MoveActual($p.X,$p.Y)
    Start-Sleep -Milliseconds 38
    $here=[ExProbe]::Cursor()
    if($here.X -ne $p.X -or $here.Y -ne $p.Y) {throw 'Unexpected cursor movement'}
    $script:lastOwnCursor=$here
    Confirm-ExPoint $here.X $here.Y $root
}
function Start-ExChord([bool]$altFirst=$false) {
    Check-ExState
    if ([ExProbe]::Down(0x10) -or [ExProbe]::Down(0x5B) -or [ExProbe]::Down(0x5C)) {throw 'User modifier down'}
    if(!$altFirst) {
        Set-ExMods 0xA2 0xA4
    } else {
        if ([ExProbe]::Down(0x11) -or [ExProbe]::Down(0x12) -or [ExProbe]::Down(1) -or [ExProbe]::Down(2) -or [ExProbe]::Down(4)) {throw 'Existing user input'}
        $script:ownAlt=0xA4;[ExProbe]::KeyInput($ownAlt,$false)
        Start-Sleep -Milliseconds 32
        $script:ownCtrl=0xA2;[ExProbe]::KeyInput($ownCtrl,$false)
        Start-Sleep -Milliseconds 46
    }
    Check-ExState
    if (![ExProbe]::Down(0x11) -or ![ExProbe]::Down(0x12)) {throw 'Invalid chord'}
}
function Send-ExKey($vk) {
    try {
        Start-ExChord
        Check-ExState
        [ExProbe]::KeyInput($vk,$false)
        [ExProbe]::KeyInput($vk,$true)
    } finally { Stop-ExMods }
}
function Show-ExPose($label) {
    Wait-Ex {Test-ExVeil} "projected $label" 5200
    $actual=[ExProbe]::Rect($plane)
    $expected=$pose.Bounds()
    if(![ExProbe]::Similar($actual,$expected,2)) {
        Start-Sleep -Milliseconds 380
        $actual=[ExProbe]::Rect($plane)
    }
    Assert-Ex ([ExProbe]::Similar($actual,$expected,2)) "$label actual=$actual expected=$expected"
    $mid=$pose.Pixel(($pose.Frame.L+$pose.Frame.W/2),($pose.Frame.T+$pose.Frame.H/2))
    Assert-Ex ([ExProbe]::Region($plane,$mid.X,$mid.Y) -match '/True$') "$label projected center inside window region"
    if ([math]::Abs($pose.roll) -gt 0.1 -and [math]::Abs($pose.yaw) -lt 0.05) {
        Assert-Ex ([ExProbe]::Region($plane,($actual.L+3),($actual.T+3)) -match '/False$') 'rotated bounding corner excluded from hit region'
    }
}
function Send-ExZoom([int]$delta) {
    $r=[ExProbe]::Frame($target)
    $script:pose=[ExProbe+Pose]::new($r)
    $pt=[ExProbe+POINT]::new([int](($r.L+$r.R)/2),[int](($r.T+$r.B)/2))
    Move-ExActual $pt $target
    try {
        Start-ExChord
        Confirm-ExPoint $pt.X $pt.Y $target
        [ExProbe]::MouseInput(0x800,$delta)
    } finally { Stop-ExMods }
    $pose.scale=[math]::Pow(1.12,$delta/120.0)
    Wait-Ex {Test-ExVeil} 'chord zoom on own Explorer' 5200
    Start-Sleep -Milliseconds 260
    Show-ExPose 'Ctrl+Alt+wheel'
}
function Send-ExDrag($origin,[int]$dx,[int]$dy,[uint32]$down,[uint32]$up,[bool]$chord,[bool]$altFirst=$false) {
    Move-ExActual $origin $plane
    if ([ExProbe]::Down(1) -or [ExProbe]::Down(2) -or [ExProbe]::Down(4)) {throw 'Existing user input'}
    try {
        if ($chord) { Start-ExChord $altFirst }
        Check-ExState
        Confirm-ExPoint $origin.X $origin.Y $plane
        $script:ownUp=$up
        [ExProbe]::MouseInput($down,0)
        Start-Sleep -Milliseconds 55
        if ($dx -or $dy) {
            foreach($i in 1..4) {
                $next=[ExProbe+POINT]::new(($origin.X+[int]($dx*$i/4)),($origin.Y+[int]($dy*$i/4)))
                Move-ExActual $next $plane
            }
        }
        [ExProbe]::MouseInput($up,0);$script:ownUp=0
    } finally {
        if ($ownUp) { [ExProbe]::MouseInput($ownUp,0);$script:ownUp=0 }
        Stop-ExMods
    }
    Start-Sleep -Milliseconds 180
}
function Select-ExFileAndScroll {
    $uia=[Windows.Automation.AutomationElement]::FromHandle($target)
    $cond=[Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ClassNameProperty,'UIItemsView')
    $list=$uia.FindFirst([Windows.Automation.TreeScope]::Descendants,$cond)
    if (!$list) {throw 'No UIItemsView'}
    $scroll=$list.GetCurrentPattern([Windows.Automation.ScrollPattern]::Pattern)
    $itemCond=[Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty,[Windows.Automation.ControlType]::ListItem)
    $items=$list.FindAll([Windows.Automation.TreeScope]::Children,$itemCond)
    $visible=@($items | Where-Object { !$_.Current.IsOffscreen -and $_.Current.Name -like 'SpinAny-sample-*' })
    $entry=$visible[4]
    $box=$entry.Current.BoundingRectangle
    $point=$pose.Pixel(($box.Left+92),($box.Top+$box.Height/2))
    $select=$entry.GetCurrentPattern([Windows.Automation.SelectionItemPattern]::Pattern)
    $name=$entry.Current.Name
    Assert-Ex (!$select.Current.IsSelected) "before click $name unselected"
    Send-ExDrag $point 0 0 2 4 $false
    Wait-Ex { $select.Current.IsSelected } 'file selected' 1600
    Assert-Ex $select.Current.IsSelected "after mapped click $name selected"
    $percent=$scroll.Current.VerticalScrollPercent
    $top=$visible[0].Current.Name
    $delta=if($percent -ge 55){360}else{-360}
    Move-ExActual $point $plane
    Check-ExState
    [ExProbe]::MouseInput(0x800,$delta)
    Wait-Ex { [math]::Abs($scroll.Current.VerticalScrollPercent-$percent) -gt 1 } 'file list scrolled' 2000
    Start-Sleep -Milliseconds 430
    $after=$scroll.Current.VerticalScrollPercent
    $items2=$list.FindAll([Windows.Automation.TreeScope]::Children,$itemCond)
    $top2=@($items2 | Where-Object { !$_.Current.IsOffscreen -and $_.Current.Name -like 'SpinAny-sample-*' })[0].Current.Name
    Assert-Ex ($top2 -and $top2 -ne $top -and (($after-$percent)*$delta -lt 0)) ("file list wheel {0} -> {1}  {2:n2}% -> {3:n2}%" -f $top,$top2,$percent,$after)
}
function Get-ExCaption([int]$code) {
    $point=Find-ExCaptionPoint $code
    return $pose.Pixel($point.X,$point.Y)
}
function Reset-ExWindow {
    Send-ExKey 8
    Wait-Ex {Test-ExRestore} 'Ctrl+Alt+Backspace' 4000
    Assert-Ex ([ExProbe]::Similar([ExProbe]::Frame($target),$original,1) -and [ExProbe]::Opacity($target) -eq 'none') "Ctrl+Alt+Backspace restored geometry, style $initialStyle and alpha"
    Start-Sleep -Milliseconds 180
}
function Test-ExColdDrag([bool]$tilt) {
    $script:pose=[ExProbe+Pose]::new([ExProbe]::Frame($target))
    $x=if ($tilt) {$cx+126} else {$cx+340}; $y=$cy-22
    $pt=[ExProbe+POINT]::new($x,$y)
    Move-ExActual $pt $target
    $down=if($tilt){8}else{2}
    try {
        Start-ExChord (!$tilt)
        Confirm-ExPoint $x $y $target
        $script:ownUp=$down*2
        [ExProbe]::MouseInput($down,0)
        Wait-Ex {Test-ExVeil} 'mouse down starts capture on untransformed Explorer' 4200
        Move-ExActual ([ExProbe+POINT]::new(($x-20),($y+17))) $plane
        # The drag must remain captured even when releasing the modifiers first.
        Stop-ExMods
        Move-ExActual ([ExProbe+POINT]::new(($x-53),($y+43))) $plane
        [ExProbe]::MouseInput($script:ownUp,0);$script:ownUp=0
    } finally {
        if ($ownUp) { [ExProbe]::MouseInput($ownUp,0);$script:ownUp=0 }
        Stop-ExMods
    }
    if ($tilt) { $pose.yaw=-53*.006; $pose.pitch=-43*.006;$name='cold right drag' }
    else { $pose.roll=[math]::Atan2(21,287)-[math]::Atan2(-22,340);$name='cold left circular drag' }
    Start-Sleep -Milliseconds 180
    Show-ExPose "$name with modifiers released before mouse-up"
    Assert-Ex ([ExProbe]::Similar([ExProbe]::Frame($target),$original,0)) 'no source move/resize by AltSnap'
    Reset-ExWindow
}
try {
    Start-ExFixture
    Start-ExSpin
    Enable-ExFixture
    Start-Sleep -Milliseconds 400
    Assert-Ex (Test-ExOwn) "fresh Explorer $target class=$([ExProbe]::Class($target)), foreground=$([ExProbe]::GetForegroundWindow()), dpi=$([ExProbe]::GetDpiForWindow($target))"
    if (!$CaptionOnly) {
        Test-ExColdDrag $true
        Test-ExColdDrag $false
    }
    Send-ExZoom (-240)
    $yellowBase=[ExProbe]::Yellow($original)
    $yellowOverlay=[ExProbe]::Yellow([ExProbe]::Rect($plane))
    Assert-Ex ($yellowBase -lt 3 -and $yellowOverlay -lt 3) "yellow pixels sampled at 72 edge points each, source=$yellowBase proxy=$yellowOverlay"
    if (!$CaptionOnly) {
        $center=[ExProbe+POINT]::new($cx,$cy)
        $edge=[ExProbe+POINT]::new(($cx+290),$cy)
        Send-ExDrag $edge 0 86 2 4 $true
        $pose.roll=[math]::Atan2(86,290)
        Show-ExPose 'left drag roll'
        Send-ExDrag $center 58 30 8 16 $true $true
        $pose.yaw=58*.006;$pose.pitch=-30*.006
        Show-ExPose 'right drag yaw+pitch'
        Send-ExDrag $center -38 31 32 64 $true
        $pose.moveX=-38;$pose.moveY=31
        Show-ExPose 'middle drag move'
        Assert-Ex ([ExProbe]::Similar([ExProbe]::Frame($target),$original,0)) 'source rectangle unchanged during all four transforms'
        Select-ExFileAndScroll
    }
    $before=[ExProbe]::Rect($plane)
    $pt=Get-ExCaption 2
    Send-ExDrag $pt -41 25 2 4 $false
    $pose.moveX-=41;$pose.moveY+=25
    Show-ExPose 'title drag'
    $after=[ExProbe]::Rect($plane)
    Assert-Ex ($after.L-$before.L -eq -41 -and $after.T-$before.T -eq 25) 'title exact move'
    $pt=Get-ExCaption 20
    Send-ExDrag $pt -102 32 2 4 $false
    Assert-Ex ((Test-ExVeil) -and ![ExProbe]::IsZoomed($target) -and ![ExProbe]::IsIconic($target)) 'drag away cancels Close'
    Reset-ExWindow
    Send-ExZoom (-240)
    $pt=Get-ExCaption 9
    Send-ExDrag $pt 0 0 2 4 $false
    Wait-Ex {[ExProbe]::IsZoomed($target)} 'Explorer maximized'
    Start-Sleep -Milliseconds 820
    $pose.Frame=[ExProbe]::Frame($target)
    "Maximized DWM frame=$($pose.Frame), window=$([ExProbe]::Rect($target)) alpha=$([ExProbe]::Opacity($target)) proxy=$([ExProbe]::Rect($plane))"
    Show-ExPose 'Maximize'
    $pt=Get-ExCaption 9
    Send-ExDrag $pt 0 0 2 4 $false
    Wait-Ex { ![ExProbe]::IsZoomed($target) } 'restore from maximize'
    Start-Sleep -Milliseconds 650
    $pose.Frame=[ExProbe]::Frame($target)
    Show-ExPose 'Restore from maximize'
    $pt=Get-ExCaption 8
    Send-ExDrag $pt 0 0 2 4 $false
    Wait-Ex { [ExProbe]::IsIconic($target) -and (Test-ExRestore) } 'minimize releases original' 4800
    Assert-Ex ([ExProbe]::IsIconic($target)) 'minimize and remove transparency'
    [void][ExProbe]::ShowWindowAsync($target,9)
    Wait-Ex { ![ExProbe]::IsIconic($target) -and [ExProbe]::IsWindowVisible($target) } 'restore sample'
    Start-Sleep -Milliseconds 470
    Enable-ExFixture
    Send-ExZoom (-120)
    Send-ExKey 0x23
    Assert-Ex ($spin.WaitForExit(4800) -and $spin.ExitCode -eq 0 -and (Test-ExRestore)) 'Ctrl+Alt+End normal exit while transformed restores Explorer'
    if (!$SkipClose) {
        Start-ExSpin
        Send-ExZoom (-240)
        $pt=Get-ExCaption 20
        Send-ExDrag $pt 0 0 2 4 $false
        Wait-Ex { ![ExProbe]::IsWindow($target) -and ![ExProbe]::IsWindowVisible($plane) } 'close button destroyed own Explorer and dismissed plane'
        Assert-Ex (![ExProbe]::IsWindow($target)) 'Close button'
        Send-Ex $control 16
        Assert-Ex ($spin.WaitForExit(4500) -and $spin.ExitCode -eq 0) 'normal controller close, exit code 0'
    }
} finally { try { Stop-ExFixture } finally { Restore-ExDesktop } }
Assert-Ex (!(Get-Process -Name SpinAny -ErrorAction SilentlyContinue)) 'no SpinAny or recovery process'
