. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'ui\help'

if (Needs-Build 'build\guide_test.exe' @('tests\windows\guide_test.cpp','build\help.obj')) {
    Invoke-Compiler tests\windows\guide_test.cpp /Fobuild\guide_test.obj /Febuild\guide_test.exe /link build\help.obj user32.lib gdi32.lib dwmapi.lib uxtheme.lib advapi32.lib
}
& .\build\guide_test.exe
if ($LASTEXITCODE) { throw 'Guide tests failed.' }
