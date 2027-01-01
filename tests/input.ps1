# Run input fixtures on a private desktop without switching to it.
. "$PSScriptRoot\..\tools\compile.ps1"

if (Needs-Build 'build\tests\input_test.exe' @('tests\windows\input_test.cpp','src\input\input.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\windows\input_test.cpp /Fobuild\obj\input_test.obj /Febuild\tests\input_test.exe /link user32.lib imm32.lib
}
& .\build\tests\input_test.exe
if ($LASTEXITCODE) { throw 'Window input tests failed.' }
