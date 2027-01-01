# Build the dedicated Win32/WebView2 sample without opening a desktop window.
. "$PSScriptRoot\..\tools\compile.ps1"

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
if (Needs-Build 'build\tests\fixture.exe' @('tests\integration\fixture.cpp','tests\fixture.ps1','tools\toolchain.ps1',"$web\WebView2.h","$web\WebView2LoaderStatic.lib")) {
    Invoke-Compiler /Ibuild\websdk tests\integration\fixture.cpp /Fobuild\obj\fixture.obj /Febuild\tests\fixture.exe /link /SUBSYSTEM:WINDOWS /LIBPATH:build\websdk
}
