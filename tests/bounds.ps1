# Opens dedicated sample windows on the current desktop to exercise projection bounds.
. "$PSScriptRoot\..\build.ps1" -CoreOnly
& "$PSScriptRoot\fixture.ps1"
if ($LASTEXITCODE) { throw 'Fixture build failed.' }

$deps=$objects + @('tests\integration\sandbox_test.cpp','tests\integration\sample.h')
if (Needs-Build 'build\tests\sandbox_test.exe' $deps) {
    Invoke-Compiler tests\integration\sandbox_test.cpp /Fobuild\obj\sandbox_test.obj /Febuild\tests\sandbox_test.exe /link @objects @libs
}
& .\build\tests\sandbox_test.exe --bounds-only
if ($LASTEXITCODE) { throw 'Projection bounds test failed.' }
