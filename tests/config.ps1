. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'app\config'
if (Needs-Build 'build\config_test.exe' @('tests\windows\config_test.cpp','src\app\system.h','build\config.obj')) {
    Invoke-Compiler tests\windows\config_test.cpp /Fobuild\config_test.obj /Febuild\config_test.exe /link build\config.obj @libs
}

# Run next to a private config.json, never the user's staged configuration.
$directory=New-Item -Path (Join-Path $build ('config-test-'+[guid]::NewGuid().ToString('N'))) -ItemType Directory
$exe=Join-Path $directory.FullName 'config_test.exe'
$json=Join-Path $directory.FullName 'config.json'
try {
    Copy-Item -LiteralPath 'build\config_test.exe' -Destination $exe
    $sample='{"modifier":"Win+CapsLock","hoverMs":270,"collapseMs":1,"edgeWidth":84,"centerMove":false,"magnetic":false,"blacklist":["Config_Test.exe"]}'
    foreach ($modifier in 'Win+CapsLock',' capslock + WIN + Win ') {
        $sample.Replace('Win+CapsLock',$modifier) | Set-Content -LiteralPath $json -Encoding UTF8
        & $exe
        if ($LASTEXITCODE) {throw "Configuration test failed for $modifier"}
    }
} finally {
    foreach ($name in 'config_test.exe','config.json') {
        $file=Join-Path $directory.FullName $name
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $directory.FullName -Force)) { Remove-Item -LiteralPath $directory.FullName }
}
