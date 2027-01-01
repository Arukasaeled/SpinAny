. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'window\veil'

if (Needs-Build 'build\tests\guard_test.exe' @('tests\windows\guard_test.cpp','build\obj\veil.obj')) {
    Invoke-Compiler tests\windows\guard_test.cpp /Fobuild\obj\guard_test.obj /Febuild\tests\guard_test.exe /link build\obj\veil.obj user32.lib
}
& .\build\tests\guard_test.exe
if ($LASTEXITCODE) { throw 'Recovery tests failed.' }
