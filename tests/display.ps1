# Default to a private desktop. The integration suite opts into live capture.
param([switch]$LiveReload)
. "$PSScriptRoot\..\build.ps1" -Stage
if ($LiveReload) { & "$PSScriptRoot\fixture.ps1" }

$dependencies = @($objects | Where-Object { $_ -notin 'build\obj\main.obj','build\obj\menu.obj' })
if (Needs-Build 'build\tests\display_test.exe' ($objects + @('tests\windows\display_test.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\windows\display_test.cpp /Fobuild\obj\display_test.obj /Febuild\tests\display_test.exe /link /SUBSYSTEM:CONSOLE @dependencies @libs
}
$directory=New-Item -Path (Join-Path $build ('tests\display-'+[guid]::NewGuid().ToString('N'))) -ItemType Directory
$exe=Join-Path $directory.FullName 'display_test.exe'
$json=Join-Path $directory.FullName 'config.json'
try {
    Copy-Item -LiteralPath 'build\tests\display_test.exe' -Destination $exe
    '{"modifier":"win + shift","edgeWidth":160,"zoomPercent":20,"zoomAtCursor":false,"magnetic":false}' | Set-Content -LiteralPath $json -Encoding UTF8
    if ($LiveReload) { & $exe --live-reload } else { & $exe }
    if ($LASTEXITCODE) { throw 'Display, configuration reload and pause recovery tests failed.' }
} finally {
    foreach ($file in $exe,$json) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $directory.FullName -Force)) { Remove-Item -LiteralPath $directory.FullName }
}
