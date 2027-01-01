# Exercise display-change and pause recovery on a private desktop.
. "$PSScriptRoot\..\build.ps1" -Stage

$dependencies = @($objects | Where-Object { $_ -notin 'build\main.obj','build\menu.obj' })
if (Needs-Build 'build\display_test.exe' ($objects + 'tests\windows\display_test.cpp')) {
    Invoke-Compiler tests\windows\display_test.cpp /Fobuild\display_test.obj /Febuild\display_test.exe /link /SUBSYSTEM:CONSOLE @dependencies @libs
}
& .\build\display_test.exe
if ($LASTEXITCODE) { throw 'Display and pause recovery tests failed.' }
