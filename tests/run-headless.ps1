# These tests can run without an interactive desktop.
. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'scene\motion'

if (Needs-Build 'build\plane_test.exe' @('tests\unit\plane_test.cpp','src\scene\plane.h','src\scene\cloth.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\plane_test.cpp /Fobuild\plane_test.obj /Febuild\plane_test.exe
}
& .\build\plane_test.exe
if ($LASTEXITCODE) { throw 'Plane tests failed.' }

if (Needs-Build 'build\motion_test.exe' @('tests\unit\motion_test.cpp','src\input\dock_hover.h','build\motion.obj')) {
    Invoke-Compiler tests\unit\motion_test.cpp /Fobuild\motion_test.obj /Febuild\motion_test.exe /link build\motion.obj
}
& .\build\motion_test.exe
if ($LASTEXITCODE) { throw 'Motion tests failed.' }

if (Needs-Build 'build\tray_test.exe' @('tests\unit\tray_test.cpp','src\ui\tray.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\tray_test.cpp /Fobuild\tray_test.obj /Febuild\tray_test.exe
}
& .\build\tray_test.exe
if ($LASTEXITCODE) { throw 'Tray tests failed.' }

if (Needs-Build 'build\wheel_target_test.exe' @('tests\unit\wheel_target_test.cpp','src\input\wheel_target.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\wheel_target_test.cpp /Fobuild\wheel_target_test.obj /Febuild\wheel_target_test.exe
}
& .\build\wheel_target_test.exe
if ($LASTEXITCODE) { throw 'Wheel target tests failed.' }

if (Needs-Build 'build\safety_keys_test.exe' @('tests\unit\safety_keys_test.cpp','src\input\safety_keys.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\safety_keys_test.cpp /Fobuild\safety_keys_test.obj /Febuild\safety_keys_test.exe
}
& .\build\safety_keys_test.exe
if ($LASTEXITCODE) { throw 'Safety key tests failed.' }

if (Needs-Build 'build\cube_faces_test.exe' @('tests\unit\cube_faces_test.cpp','src\scene\cube_faces.h','tools\toolchain.ps1')) {
    Invoke-Compiler tests\unit\cube_faces_test.cpp /Fobuild\cube_faces_test.obj /Febuild\cube_faces_test.exe
}
& .\build\cube_faces_test.exe
if ($LASTEXITCODE) { throw 'Cube preparation tests failed.' }
