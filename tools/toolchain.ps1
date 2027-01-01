$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$build = Join-Path $root 'build'
[void](New-Item -ItemType Directory -Force -Path "$build\obj","$build\tests")
if (!$env:VCToolsInstallDir) {
    $x86 = [Environment]::GetFolderPath('ProgramFilesX86')
    $locator = "$x86\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = if (Test-Path -LiteralPath $locator) { & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
    $vs = @($vs, "$x86\Microsoft Visual Studio\2022\BuildTools", "$env:ProgramFiles\Microsoft Visual Studio\2022\Community") |
        Where-Object { $_ -and (Test-Path -LiteralPath "$_\VC\Tools\MSVC") } | Select-Object -First 1
    if (!$vs) { throw 'Install Visual Studio C++ build tools for x64.' }
    $vc = (Get-ChildItem -LiteralPath "$vs\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
} else { $vc = $env:VCToolsInstallDir }
$sdk = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$ver = $env:SPINANY_WINDOWS_SDK_VERSION
if (!$ver) {
    $ver = (Get-ChildItem -LiteralPath "$sdk\Include" -Directory | Where-Object { Test-Path -LiteralPath "$($_.FullName)\cppwinrt\winrt\Windows.Graphics.Capture.h" } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
}
if (!$ver -or !(Test-Path -LiteralPath "$sdk\Include\$ver\cppwinrt\winrt\Windows.Graphics.Capture.h")) {
    throw "Windows SDK with C++/WinRT headers required. Requested SDK: $ver"
}
$toolPath = "$vc\bin\Hostx64\x64;$sdk\bin\$ver\x64;"
if (!$env:PATH.StartsWith($toolPath, [StringComparison]::OrdinalIgnoreCase)) {
    Write-Host "MSVC $(Split-Path -Leaf $vc) (x64), Windows SDK $ver"
    $env:PATH = $toolPath + $env:PATH
}
$env:INCLUDE = "$vc\include;$sdk\Include\$ver\ucrt;$sdk\Include\$ver\shared;$sdk\Include\$ver\um;$sdk\Include\$ver\winrt;$sdk\Include\$ver\cppwinrt"
$env:LIB = "$vc\lib\x64;$sdk\Lib\$ver\ucrt\x64;$sdk\Lib\$ver\um\x64"
$cxx = '/nologo /std:c++20 /permissive- /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /Ibuild\obj /Isrc'.Split(' ')
$libs = 'user32.lib advapi32.lib uxtheme.lib gdi32.lib shell32.lib ole32.lib dwmapi.lib windowsapp.lib d3d11.lib dcomp.lib dxgi.lib'.Split(' ')
function Invoke-Compiler {
    & cl.exe @cxx @args
    if ($LASTEXITCODE) { throw "Compilation failed ($LASTEXITCODE)" }
}
