# Run on an idle desktop, separately from the functional checks.
. "$PSScriptRoot\..\build.ps1" -CoreOnly
if (Needs-Build 'build\latency.exe' ($objects + @('tests\integration\latency.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\latency.cpp /Fobuild\latency.obj /Febuild\latency.exe /link @objects @libs
}
& .\build\latency.exe
if ($LASTEXITCODE) { throw 'Desktop timing run failed.' }
