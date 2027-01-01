# Run from a normal interactive desktop. Only the test fixture uses WebView2.
. "$PSScriptRoot\..\build.ps1" -CoreOnly
& "$PSScriptRoot\run-headless.ps1"

& "$PSScriptRoot\input.ps1"

& "$PSScriptRoot\recovery.ps1"

if (Needs-Build 'build\filter_test.exe' @('tests\integration\filter_test.cpp','build\render.obj')) {
    Invoke-Compiler tests\integration\filter_test.cpp /Fobuild\filter_test.obj /Febuild\filter_test.exe /link build\render.obj @libs
}
& .\build\filter_test.exe
if ($LASTEXITCODE) { throw 'D3D11 sampling tests failed.' }

$web = "$build\websdk"
if (!(Test-Path -LiteralPath "$web\WebView2LoaderStatic.lib") -or !(Test-Path -LiteralPath "$web\WebView2.h")) {
    [void](New-Item -Path $web -ItemType Directory -Force)
    $url = 'https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4402.50/microsoft.web.webview2.1.0.4402.50.nupkg'
    Invoke-WebRequest -Uri $url -OutFile "$web\webview.nupkg" -UseBasicParsing
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $package = [IO.Compression.ZipFile]::OpenRead("$web\webview.nupkg")
    try {
        foreach ($item in 'include/WebView2.h','x64/WebView2LoaderStatic.lib') {
            $member = $package.GetEntry("build/native/$item")
            [IO.Compression.ZipFileExtensions]::ExtractToFile($member,"$web\$($member.Name)",$true)
        }
    } finally { $package.Dispose() }
}
if (Needs-Build 'build\fixture.exe' @('tests\integration\fixture.cpp',"$web\WebView2.h","$web\WebView2LoaderStatic.lib")) {
    Invoke-Compiler /Ibuild\websdk tests\integration\fixture.cpp /Fobuild\fixture.obj /Febuild\fixture.exe /link /SUBSYSTEM:WINDOWS /LIBPATH:build\websdk
}
if (Needs-Build 'build\integration.exe' ($objects + @('tests\integration\integration.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\integration.cpp /Fobuild\integration.obj /Febuild\integration.exe /link @objects @libs
}
& .\build\integration.exe
if ($LASTEXITCODE) { throw 'Desktop integration tests failed.' }

if (Needs-Build 'build\sandbox_test.exe' ($objects + @('tests\integration\sandbox_test.cpp','tests\integration\sample.h'))) {
    Invoke-Compiler tests\integration\sandbox_test.cpp /Fobuild\sandbox_test.obj /Febuild\sandbox_test.exe /link @objects @libs
}
& .\build\sandbox_test.exe
if ($LASTEXITCODE) { throw 'Sandbox window tests failed.' }
