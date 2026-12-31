# These tests can run without an interactive desktop.
. "$PSScriptRoot\..\build.ps1" -CoreOnly

if (Needs-Build 'build\plane_test.exe' @('tests\plane_test.cpp','src\plane.h','src\cloth.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\plane_test.cpp /Fobuild\plane_test.obj /Febuild\plane_test.exe
}
& .\build\plane_test.exe
if ($LASTEXITCODE) { throw 'Plane tests failed.' }

if (Needs-Build 'build\motion_test.exe' @('tests\motion_test.cpp','src\dock_hover.h','build\motion.obj')) {
    Invoke-Compiler tests\motion_test.cpp /Fobuild\motion_test.obj /Febuild\motion_test.exe /link build\motion.obj
}
& .\build\motion_test.exe
if ($LASTEXITCODE) { throw 'Motion tests failed.' }
