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
    if (Needs-Build "build\$shader.h" 'src\plane.hlsl') {
        & fxc.exe /nologo /T "$($shader)_4_0" /E $shader.ToUpper() /Fh "build\$shader.h" /Vn "g_$shader" src\plane.hlsl
        if ($LASTEXITCODE) { throw 'Shader compilation failed' }
    }
}

$headers = @{
    config = @('src\config.h')
    capture = @('src\capture.h')
    render = @('src\render.h','src\render_gpu.h','src\plane.h','build\vs.h','build\ps.h')
    veil = @('src\veil.h')
    motion = @('src\motion.h','src\cloth.h','src\plane.h')
    surface = @('src\surface.h','src\input.h','src\render.h','src\capture.h','src\veil.h')
    help = @('src\help.h')
    mouse = @('src\mouse.h','src\safety_keys.h','src\wheel_target.h')
}
foreach ($name in 'motion','help','mouse') { $headers[$name] += @('src\config.h') }
$headers.surface += $headers.motion
$headers.layout = $headers.surface + @('src\layout.h','src\cube_faces.h')
$headers.menu = $headers.layout + 'src\menu.h'
$headers.help += 'src\system.h'
$headers.menu += 'src\system.h'
$headers.main = @('src\hint.h','src\system.h','src\dock_hover.h','src\tray.h') + $headers.menu + $headers.help + $headers.mouse
$modules = @('capture','render','veil','motion','surface','layout')
if (!$CoreOnly) { $modules += 'config','help','mouse','menu','main' }
$objects = @()
foreach ($name in $modules) {
    $src = "src\$name.cpp"
    $obj = "build\$name.obj"
    if (Needs-Build $obj (@($src,'tools\toolchain.ps1') + $headers[$name])) {
        Invoke-Compiler /c $src "/Fo$obj"
    }
    $objects += $obj
}
if (!$CoreOnly) {
    if (Needs-Build 'build\SpinAny.res' @('src\SpinAny.rc','src\SpinAny.ico','VERSION','build.ps1')) {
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
        & rc.exe /nologo /Isrc /Ibuild /fobuild\SpinAny.res src\SpinAny.rc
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
