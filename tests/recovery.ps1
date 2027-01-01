. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'window\veil'

if (Needs-Build 'build\guard_test.exe' @('tests\windows\guard_test.cpp','build\veil.obj')) {
    Invoke-Compiler tests\windows\guard_test.cpp /Fobuild\guard_test.obj /Febuild\guard_test.exe /link build\veil.obj user32.lib
}
& .\build\guard_test.exe
if ($LASTEXITCODE) { throw 'Recovery tests failed.' }
