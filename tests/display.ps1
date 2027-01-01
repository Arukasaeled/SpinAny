# Exercise display-change and pause recovery on a private desktop.
. "$PSScriptRoot\..\build.ps1" -Stage

$dependencies = @($objects | Where-Object { $_ -notin 'build\obj\main.obj','build\obj\menu.obj' })
if (Needs-Build 'build\tests\display_test.exe' ($objects + 'tests\windows\display_test.cpp')) {
    Invoke-Compiler tests\windows\display_test.cpp /Fobuild\obj\display_test.obj /Febuild\tests\display_test.exe /link /SUBSYSTEM:CONSOLE @dependencies @libs
}
& .\build\tests\display_test.exe
if ($LASTEXITCODE) { throw 'Display and pause recovery tests failed.' }
