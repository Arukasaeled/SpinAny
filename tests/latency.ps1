# Run on an idle desktop, separately from the functional checks.
. "$PSScriptRoot\..\build.ps1" -CoreOnly
& "$PSScriptRoot\fixture.ps1"
if (Needs-Build 'build\tests\latency.exe' ($objects + @('tests\integration\latency.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\latency.cpp /Fobuild\obj\latency.obj /Febuild\tests\latency.exe /link @objects @libs
}
& .\build\tests\latency.exe
if ($LASTEXITCODE) { throw 'Desktop timing run failed.' }
