# Run from a normal interactive desktop. Only the test fixture uses WebView2.
. "$PSScriptRoot\..\build.ps1" -CoreOnly
& "$PSScriptRoot\run-headless.ps1"

& "$PSScriptRoot\input.ps1"

& "$PSScriptRoot\recovery.ps1"

if (Needs-Build 'build\tests\filter_test.exe' @('tests\integration\filter_test.cpp','build\obj\render.obj')) {
    Invoke-Compiler tests\integration\filter_test.cpp /Fobuild\obj\filter_test.obj /Febuild\tests\filter_test.exe /link build\obj\render.obj @libs
}
& .\build\tests\filter_test.exe
if ($LASTEXITCODE) { throw 'D3D11 sampling tests failed.' }

& "$PSScriptRoot\fixture.ps1"
if (Needs-Build 'build\tests\integration.exe' ($objects + @('tests\integration\integration.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\integration.cpp /Fobuild\obj\integration.obj /Febuild\tests\integration.exe /link @objects @libs
}
& .\build\tests\integration.exe
if ($LASTEXITCODE) { throw 'Desktop integration tests failed.' }

if (Needs-Build 'build\tests\sandbox_test.exe' ($objects + @('tests\integration\sandbox_test.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\sandbox_test.cpp /Fobuild\obj\sandbox_test.obj /Febuild\tests\sandbox_test.exe /link @objects @libs
}
& .\build\tests\sandbox_test.exe
if ($LASTEXITCODE) { throw 'Sandbox window tests failed.' }

& "$PSScriptRoot\display.ps1" -LiveReload
