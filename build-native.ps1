#Requires -Version 5.1
[CmdletBinding()]
param(
    [switch]$Pack,
    [switch]$Start,
    [string]$Generator = 'Visual Studio 18 2026',
    [ValidatePattern('^(?:[A-Za-z0-9][A-Za-z0-9_-]{0,39})?$')][string]$PackageLabel = ''
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
& (Join-Path $PSScriptRoot 'scripts\get-concord.ps1')
$build = Join-Path $PSScriptRoot 'build-native\msvc'
$sdk = Join-Path $PSScriptRoot 'build-native\sdk'

function Invoke-BuildTool {
    param([string]$Name, [string[]]$Arguments)
    & $Name @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Name failed (exit code $LASTEXITCODE)" }
}

# Only qtbase and Qt SVG are needed. Use the project-local SDK cache and
# verify the official archives before extracting them, including on retries.
if (-not (Test-Path -LiteralPath (Join-Path $sdk 'lib\cmake\Qt6Svg\Qt6SvgConfig.cmake')) -or
    -not (Test-Path -LiteralPath (Join-Path $sdk 'bin\Qt6Widgets.dll'))) {
    [void][IO.Directory]::CreateDirectory($sdk)
    $repo = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_683/qt6_683/qt.qt6.683.win64_msvc2022_64'
    $archives = [ordered]@{
        qtbase = '41688269FAC0565DB956C66D9EECAE777D16197E0C02CD81B88640C1F5D73D3F'
        qtsvg = '48D1D798894CBF8696A0010FCFDEAFEA652B35159C56EA2060EE85CE3D0048F7'
    }
    foreach($mod in $archives.Keys) {
        $file = Join-Path $sdk "$mod.7z"
        $name = "6.8.3-0-202503201308$mod-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z"
        if (-not (Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file).Hash -ne $archives[$mod]) {
            Invoke-BuildTool 'curl.exe' @('-fSL','--retry','2','--proto','=https','--proto-redir','=https','-o',$file,"$repo/$name")
        }
        if ((Get-FileHash -LiteralPath $file).Hash -ne $archives[$mod]) {throw "Invalid Qt archive: $mod"}
        Invoke-BuildTool 'tar.exe' @('-xf',$file,'-C',$sdk)
    }
}
Invoke-BuildTool 'cmake.exe' @('-S',$PSScriptRoot,'-B',$build,'-G',$Generator,'-A','x64')
Invoke-BuildTool 'cmake.exe' @('--build',$build,'--config','Release','--target','MaoLink','--parallel','4')
$app = Join-Path $build 'Release\MaoLink.exe'
$check = Start-Process -FilePath $app -ArgumentList '--self-test' -WorkingDirectory (Split-Path -Parent $app) -WindowStyle Hidden -PassThru
if (-not $check.WaitForExit(90000)) {
    $check.Kill()
    throw 'MaoLink self-test timed out.'
}
if ($check.ExitCode -ne 0) { throw "MaoLink self-test failed ($($check.ExitCode))." }
Write-Output 'MaoLink self-test passed.'
if ($Pack) { & (Join-Path $PSScriptRoot 'pack-native.ps1') -PackageLabel $PackageLabel }
if ($Start) {
    # Opt-in interactive launch from the user's own start command.
    Start-Process -FilePath (Join-Path $build 'Release\MaoLink.exe') -WorkingDirectory (Join-Path $build 'Release')
}
