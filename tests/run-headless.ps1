# These tests can run without an interactive desktop.
. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'scene\motion'

if (Needs-Build 'build\tests\plane_test.exe' @('tests\unit\plane_test.cpp','src\scene\plane.h','src\scene\cloth.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\plane_test.cpp /Fobuild\obj\plane_test.obj /Febuild\tests\plane_test.exe
}
& .\build\tests\plane_test.exe
if ($LASTEXITCODE) { throw 'Plane tests failed.' }

if (Needs-Build 'build\tests\motion_test.exe' @('tests\unit\motion_test.cpp','src\input\dock_hover.h','build\obj\motion.obj')) {
    Invoke-Compiler tests\unit\motion_test.cpp /Fobuild\obj\motion_test.obj /Febuild\tests\motion_test.exe /link build\obj\motion.obj
}
& .\build\tests\motion_test.exe
if ($LASTEXITCODE) { throw 'Motion tests failed.' }

if (Needs-Build 'build\tests\tray_test.exe' @('tests\unit\tray_test.cpp','src\ui\tray.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\tray_test.cpp /Fobuild\obj\tray_test.obj /Febuild\tests\tray_test.exe
}
& .\build\tests\tray_test.exe
if ($LASTEXITCODE) { throw 'Tray tests failed.' }

if (Needs-Build 'build\tests\wheel_target_test.exe' @('tests\unit\wheel_target_test.cpp','src\input\wheel_target.h','src\input\mouse.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\wheel_target_test.cpp /Fobuild\obj\wheel_target_test.obj /Febuild\tests\wheel_target_test.exe
}
& .\build\tests\wheel_target_test.exe
if ($LASTEXITCODE) { throw 'Wheel target tests failed.' }

if (Needs-Build 'build\tests\safety_keys_test.exe' @('tests\unit\safety_keys_test.cpp','src\input\safety_keys.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\safety_keys_test.cpp /Fobuild\obj\safety_keys_test.obj /Febuild\tests\safety_keys_test.exe
}
& .\build\tests\safety_keys_test.exe
if ($LASTEXITCODE) { throw 'Safety key tests failed.' }

if (Needs-Build 'build\tests\cube_faces_test.exe' @('tests\unit\cube_faces_test.cpp','src\scene\cube_faces.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\cube_faces_test.cpp /Fobuild\obj\cube_faces_test.obj /Febuild\tests\cube_faces_test.exe
}
& .\build\tests\cube_faces_test.exe
if ($LASTEXITCODE) { throw 'Cube preparation tests failed.' }

if (Needs-Build 'build\tests\arc_rail_test.exe' @('tests\unit\arc_rail_test.cpp','src\scene\arc_rail.h','src\scene\plane.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\arc_rail_test.cpp /Fobuild\obj\arc_rail_test.obj /Febuild\tests\arc_rail_test.exe
}
& .\build\tests\arc_rail_test.exe
if ($LASTEXITCODE) { throw 'Arc rail tests failed.' }
