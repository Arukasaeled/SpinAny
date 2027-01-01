. "$PSScriptRoot\..\tools\toolchain.ps1"
$directory=New-Item -Path (Join-Path $build ('config-test-'+[guid]::NewGuid().ToString('N'))) -ItemType Directory
$exe=Join-Path $directory.FullName 'config_test.exe'
$json=Join-Path $directory.FullName 'config.json'
try {
    '{"modifier":"Win+CapsLock","hoverMs":270,"collapseMs":1,"edgeWidth":84,"centerMove":false,"magnetic":false,"blacklist":["Config_Test.exe"]}' |
        Set-Content -LiteralPath $json -Encoding UTF8
    Invoke-Compiler tests\windows\config_test.cpp src\app\config.cpp "/Fo$($directory.FullName)\\" "/Fe$exe" /link @libs
    & $exe
    if ($LASTEXITCODE) {throw 'Configuration test failed'}
} finally {
    foreach ($name in 'config_test.obj','config.obj','config_test.exe','config.json') {
        $file=Join-Path $directory.FullName $name
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $directory.FullName -Force)) { Remove-Item -LiteralPath $directory.FullName }
}
