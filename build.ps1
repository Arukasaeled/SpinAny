param([switch]$CoreOnly,[switch]$Rebuild,[switch]$Stage)
. "$PSScriptRoot\tools\toolchain.ps1"

function Needs-Build($out, $deps) {
    if ($Rebuild -or !(Test-Path -LiteralPath $out)) { return $true }
    $stamp = (Get-Item -LiteralPath $out).LastWriteTimeUtc
    foreach ($dep in $deps) {
        if ((Get-Item -LiteralPath $dep).LastWriteTimeUtc -gt $stamp) { return $true }
    }
    return $false
}

foreach ($shader in 'vs','ps') {
    if (Needs-Build "build\$shader.h" 'src\graphics\plane.hlsl') {
        & fxc.exe /nologo /T "$($shader)_4_0" /E $shader.ToUpper() /Fh "build\$shader.h" /Vn "g_$shader" src\graphics\plane.hlsl
        if ($LASTEXITCODE) { throw 'Shader compilation failed' }
    }
}

$headers = @{
    config = @('src\app\config.h')
    capture = @('src\graphics\capture.h')
    render = @('src\graphics\render.h','src\graphics\render_gpu.h','src\scene\plane.h','build\vs.h','build\ps.h')
    veil = @('src\window\veil.h')
    motion = @('src\scene\motion.h','src\scene\cloth.h','src\scene\plane.h')
    surface = @('src\window\surface.h','src\input\input.h','src\graphics\render.h','src\graphics\capture.h','src\window\veil.h')
    help = @('src\ui\help.h')
    mouse = @('src\input\mouse.h','src\input\safety_keys.h','src\input\wheel_target.h')
}
foreach ($name in 'motion','help','mouse') { $headers[$name] += @('src\app\config.h') }
$headers.surface += $headers.motion
$headers.layout = $headers.surface + @('src\scene\layout.h','src\scene\cube_faces.h')
$headers.menu = $headers.layout + 'src\ui\menu.h'
$headers.help += 'src\app\system.h'
$headers.menu += 'src\app\system.h'
$headers.main = @('src\ui\hint.h','src\app\system.h','src\input\dock_hover.h','src\ui\tray.h') + $headers.menu + $headers.help + $headers.mouse
$modules = @('graphics\capture','graphics\render','window\veil','scene\motion','window\surface','scene\layout')
if (!$CoreOnly) { $modules += 'app\config','ui\help','input\mouse','ui\menu','app\main' }
$objects = @()
foreach ($module in $modules) {
    $name = Split-Path -Leaf $module
    $src = "src\$module.cpp"
    $obj = "build\$name.obj"
    if (Needs-Build $obj (@($src,'tools\toolchain.ps1') + $headers[$name])) {
        Invoke-Compiler /c $src "/Fo$obj"
    }
    $objects += $obj
}
if (!$CoreOnly) {
    if (Needs-Build 'build\SpinAny.res' @('src\ui\SpinAny.rc','src\ui\SpinAny.ico','VERSION','build.ps1')) {
        $version = (Get-Content -Raw -LiteralPath 'VERSION').Trim()
        if ($version -notmatch '^(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})$') {
            throw 'VERSION must contain a version in major.minor.patch form.'
        }
        $versionParts = @($version.Split('.') | ForEach-Object { [int]$_ })
        if ($versionParts | Where-Object { $_ -gt 65535 }) { throw 'VERSION fields cannot exceed 65535.' }
        Set-Content -LiteralPath 'build\spinany_version.h' -Encoding Ascii -Value @(
            "#define SPINANY_VERSION_NUM $($versionParts -join ','),0"
            "#define SPINANY_VERSION_TEXT `"$version`""
        )
        & rc.exe /nologo /Isrc\ui /Ibuild /fobuild\SpinAny.res src\ui\SpinAny.rc
        if ($LASTEXITCODE) { throw 'Resource compilation failed' }
    }
    $objects += 'build\SpinAny.res'
    $exe = if ($Stage) { 'build\SpinAny.exe' } else { 'SpinAny.exe' }
    if (Needs-Build $exe ($objects + 'build.ps1')) {
        & link.exe /nologo /SUBSYSTEM:WINDOWS "/OUT:$exe" /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA @objects @libs "/MANIFEST:EMBED" "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'"
        if ($LASTEXITCODE) { throw 'Link failed' }
    }
    Write-Host "Ready: $root\$exe"
}
