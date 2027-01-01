. "$PSScriptRoot\toolchain.ps1"

function Needs-Build($out, $deps) {
    if ($Rebuild -or !(Test-Path -LiteralPath $out)) { return $true }
    $stamp = (Get-Item -LiteralPath $out).LastWriteTimeUtc
    foreach ($dep in $deps) {
        if ((Get-Item -LiteralPath $dep).LastWriteTimeUtc -gt $stamp) { return $true }
    }
    return $false
}

function Write-SpinVersionHeader {
    if (Needs-Build 'build\obj\spinany_version.h' @('VERSION','tools\compile.ps1')) {
        $version = (Get-Content -Raw -LiteralPath 'VERSION').Trim()
        if ($version -notmatch '^(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})$') {
            throw 'VERSION must contain a version in major.minor.patch form.'
        }
        $versionParts = @($version.Split('.') | ForEach-Object { [int]$_ })
        if ($versionParts | Where-Object { $_ -gt 65535 }) { throw 'VERSION fields cannot exceed 65535.' }
        Set-Content -LiteralPath 'build\obj\spinany_version.h' -Encoding Ascii -Value @(
            "#define SPINANY_VERSION_NUM $($versionParts -join ','),0"
            "#define SPINANY_VERSION_TEXT `"$version`""
        )
    }
}

$headers = @{
    config = @('src\app\config.h')
    capture = @('src\graphics\capture.h')
    render = @('src\graphics\render.h','src\graphics\render_gpu.h','src\graphics\capture.h','src\scene\plane.h','build\obj\vs.h','build\obj\ps.h')
    veil = @('src\window\veil.h')
    motion = @('src\scene\motion.h','src\scene\cloth.h','src\scene\plane.h')
    surface = @('src\window\surface.h','src\input\input.h','src\graphics\render.h','src\graphics\capture.h','src\window\veil.h')
    help = @('src\ui\help.h','build\obj\spinany_version.h')
    mouse = @('src\input\mouse.h','src\input\safety_keys.h','src\input\wheel_target.h')
}
$headers.surface += $headers.motion
$headers.layout = $headers.surface + @('src\scene\layout.h','src\scene\cube_faces.h')
$headers.menu = $headers.layout + 'src\ui\menu.h'
# Settings affect gesture motion and both layout zoom modes, without leaking into surface dependencies.
$headers.motion += $headers.config
$headers.layout += $headers.config
$headers.help += @('src\app\system.h','src\app\config.h')
$headers.menu += 'src\app\config.h'
$headers.main = @('src\ui\hint.h','src\app\system.h','src\input\dock_hover.h','src\ui\tray.h') + $headers.menu + $headers.help + $headers.mouse

# A focused test can request a single product object without loading the
# capture or graphics modules. The full application uses the same dependencies.
function Invoke-SpinCompile([string]$module) {
    $name = Split-Path -Leaf $module
    $src = "src\$module.cpp"
    $obj = "build\obj\$name.obj"
    if (Needs-Build $obj (@($src,'tools\toolchain.ps1','tools\compile.ps1') + $headers[$name])) {
        Invoke-Compiler /c $src "/Fo$obj"
    }
}
