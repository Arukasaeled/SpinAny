param([switch]$CoreOnly,[switch]$Rebuild,[switch]$Stage)
. "$PSScriptRoot\tools\compile.ps1"

foreach ($shader in 'vs','ps') {
    if (Needs-Build "build\obj\$shader.h" 'src\graphics\plane.hlsl') {
        & fxc.exe /nologo /T "$($shader)_4_0" /E $shader.ToUpper() /Fh "build\obj\$shader.h" /Vn "g_$shader" src\graphics\plane.hlsl
        if ($LASTEXITCODE) { throw 'Shader compilation failed' }
    }
}

$modules = @('graphics\capture','graphics\render','window\veil','scene\motion','window\surface','scene\layout')
if (!$CoreOnly) {
    Write-SpinVersionHeader
    $modules += 'app\config','ui\help','input\mouse','ui\menu','app\main'
}
$objects = @()
foreach ($module in $modules) {
    Invoke-SpinCompile $module
    $objects += "build\obj\$(Split-Path -Leaf $module).obj"
}
if (!$CoreOnly) {
    if (Needs-Build 'build\obj\SpinAny.res' @('src\ui\SpinAny.rc','src\ui\SpinAny.ico','build\obj\spinany_version.h','build.ps1')) {
        & rc.exe /nologo /Isrc\ui /Ibuild\obj /fobuild\obj\SpinAny.res src\ui\SpinAny.rc
        if ($LASTEXITCODE) { throw 'Resource compilation failed' }
    }
    $objects += 'build\obj\SpinAny.res'
    $exe = if ($Stage) { 'build\SpinAny.exe' } else { 'SpinAny.exe' }
    if (Needs-Build $exe ($objects + 'build.ps1')) {
        & link.exe /nologo /SUBSYSTEM:WINDOWS "/OUT:$exe" /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA @objects @libs "/MANIFEST:EMBED" "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'"
        if ($LASTEXITCODE) { throw 'Link failed' }
    }
    Write-Host "Ready: $root\$exe"
}
