# Run input fixtures on a private desktop without switching to it.
. "$PSScriptRoot\..\build.ps1" -CoreOnly

if (Needs-Build 'build\input_test.exe' @('tests\windows\input_test.cpp','src\input\input.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\windows\input_test.cpp /Fobuild\input_test.obj /Febuild\input_test.exe /link user32.lib imm32.lib
}
& .\build\input_test.exe
if ($LASTEXITCODE) { throw 'Window input tests failed.' }
