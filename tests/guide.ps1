. "$PSScriptRoot\..\tools\compile.ps1"
Write-SpinVersionHeader
Invoke-SpinCompile 'ui\help'

if (Needs-Build 'build\tests\guide_test.exe' @('tests\windows\guide_test.cpp','build\obj\help.obj')) {
    Invoke-Compiler tests\windows\guide_test.cpp /Fobuild\obj\guide_test.obj /Febuild\tests\guide_test.exe /link build\obj\help.obj user32.lib gdi32.lib dwmapi.lib uxtheme.lib advapi32.lib
}
& .\build\tests\guide_test.exe
if ($LASTEXITCODE) { throw 'Guide tests failed.' }
