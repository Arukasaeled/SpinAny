. "$PSScriptRoot\..\tools\compile.ps1"
Invoke-SpinCompile 'app\config'
if (Needs-Build 'build\tests\config_test.exe' @('tests\windows\config_test.cpp','src\app\system.h','build\obj\config.obj')) {
    Invoke-Compiler tests\windows\config_test.cpp /Fobuild\obj\config_test.obj /Febuild\tests\config_test.exe /link build\obj\config.obj @libs
}

# Run next to a private config.json, never the user's staged configuration.
$directory=New-Item -Path (Join-Path $build ('tests\config-test-'+[guid]::NewGuid().ToString('N'))) -ItemType Directory
$exe=Join-Path $directory.FullName 'config_test.exe'
$json=Join-Path $directory.FullName 'config.json'
try {
    Copy-Item -LiteralPath 'build\tests\config_test.exe' -Destination $exe
    & $exe defaults
    if ($LASTEXITCODE) {throw 'A missing file must use the defaults'}
    $sample='{"modifier":"Win+CapsLock","hoverMs":270,"collapseMs":1,"edgeWidth":84,"zoomPercent":51,"zoomAtCursor":false,"centerMove":false,"magnetic":false,"blacklist":["Config_Test.exe"]}'
    foreach ($modifier in 'Win+CapsLock',' capslock + WIN + Win ') {
        $sample.Replace('Win+CapsLock',$modifier) | Set-Content -LiteralPath $json -Encoding UTF8
        & $exe
        if ($LASTEXITCODE) {throw "Configuration test failed for $modifier"}
    }
    [IO.File]::WriteAllText($json,'{"zoomPercent":1}')
    & $exe 'zoom-low'
    if ($LASTEXITCODE) {throw 'A zoom percentage below its range must clamp to 2'}
    $invalid=@{
        modifier='{"modifier":"Ctrl+ +Win"}'
        hoverMs='{"modifier":"Win","hoverMs":"300"}'
        magnetic='{"modifier":"Win","magnetic":1}'
        zoomPercent='{"modifier":"Win","zoomPercent":"12"}'
        zoomAtCursor='{"modifier":"Win","zoomAtCursor":1}'
        blacklist='{"modifier":"Win","blacklist":["app.exe\u0000ignored"]}'
        JSON='{"modifier":'
    }
    foreach ($field in $invalid.Keys) {
        [IO.File]::WriteAllText($json,$invalid[$field])
        & $exe $field
        if ($LASTEXITCODE) {throw "Invalid $field was not reported correctly"}
    }
    [IO.File]::WriteAllBytes($json,[byte[]](0x7b,0x22,0xff,0x22,0x3a,0x31,0x7d))
    & $exe 'UTF-8'
    if ($LASTEXITCODE) {throw 'Invalid UTF-8 must not be silently replaced'}
    [IO.File]::WriteAllText($json,'{}'.PadRight(65536))
    & $exe defaults
    if ($LASTEXITCODE) {throw 'A 64 KiB configuration must load'}
    [IO.File]::AppendAllText($json,' ')
    & $exe '64 KiB'
    if ($LASTEXITCODE) {throw 'An oversized configuration must be rejected'}
    Write-Host 'Defaults, preservation on failure, field diagnostics, UTF-8 and file size checks passed.'
} finally {
    foreach ($name in 'config_test.exe','config.json') {
        $file=Join-Path $directory.FullName $name
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $directory.FullName -Force)) { Remove-Item -LiteralPath $directory.FullName }
}
