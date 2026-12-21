#requires -Version 7.2
# Pinned Windows host toolchain. -Fetch is the only way to initiate downloads.
param([Parameter(Mandatory)][string]$Cache,
      [Parameter(Mandatory)][string[]]$QtNames,
      [switch]$Fetch)
$ErrorActionPreference='Stop'
function Install-MaoDependency {
    param([string]$Archive,[string]$Sha256,[string]$Uri,[string]$Target,[string]$Member,[string]$Marker)
    $final=Join-Path $Cache $Target
    if (Test-Path -LiteralPath (Join-Path $final $Marker) -PathType Leaf) { return }
    if (Test-Path -LiteralPath $final) { throw "Incomplete toolchain directory $final" }
    $bundle=Join-Path $Cache $Archive
    if (!(Test-Path -LiteralPath $bundle)) {
        if (!$Fetch) {throw "Missing $Archive. Run build-android.ps1 -Fetch to provision the pinned dependencies."}
        Write-Host "Fetching $Archive"
        $partial="$bundle.$([Guid]::NewGuid().ToString('N')).download"
        Invoke-WebRequest -Uri $Uri -OutFile $partial -MaximumRetryCount 2 -RetryIntervalSec 3
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $partial).Hash -ne $Sha256) {throw "Checksum mismatch for $Archive"}
        Move-Item -LiteralPath $partial -Destination $bundle
    } elseif ((Get-FileHash -Algorithm SHA256 -LiteralPath $bundle).Hash -ne $Sha256) {
        throw "Checksum mismatch for $Archive"
    }
    $temp=Join-Path $Cache ('unpack-'+[Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp |Out-Null
    tar.exe -xf $bundle -C $temp
    if ($LASTEXITCODE) {throw "Cannot extract $Archive"}
    $source=if ($Member) {Join-Path $temp $Member} else {$temp}
    $source=(Resolve-Path -LiteralPath $source).ProviderPath
    $prefix=(Resolve-Path -LiteralPath $Cache).ProviderPath.TrimEnd('\')+'\'
    if (!$source.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase) -or
        ![IO.Path]::GetFullPath($final).StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase) -or
        !(Test-Path -LiteralPath (Join-Path $source $Marker) -PathType Leaf)) {throw "Unexpected archive layout for $Archive"}
    New-Item -ItemType Directory -Path (Split-Path -Parent $final) -Force|Out-Null
    Move-Item -LiteralPath $source -Destination $final
    if ($Member -and !(Get-ChildItem -LiteralPath $temp -Force)) {Remove-Item -LiteralPath $temp}
}
$android='https://dl.google.com/android/repository'
Install-MaoDependency 'jdk.zip' 'EAFBA0944F777ABDC74D5AAD16049C9B5A1275B6CE99E2939BA9F7F3E6F08C87' 'https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip' 'jdk\jdk-17.0.21.1+2' 'jdk-17.0.21.1+2' 'bin\javac.exe'
Install-MaoDependency 'platform.zip' '37607369A28C5B640B3A7998868D45898EBCB777565A0E85F9ACF36F29631D2E' "$android/platform-36_r02.zip" 'sdk\platforms\android-36' 'android-36' 'android.jar'
Install-MaoDependency 'build-tools.zip' 'AA1095CB14D83E483818A748A2C06FAAEB8E601561B06A356A119A1B2CA280D3' "$android/build-tools_r36_windows.zip" 'sdk\build-tools\36.0.0' 'android-16' 'aapt2.exe'
Install-MaoDependency 'ndk.zip' '4F83A1A87EA0D33AE2B43812CE27B768BE949BC78ACF90B955134D19E3068F1C' "$android/android-ndk-r29-windows.zip" 'ndk\android-ndk-r29' 'android-ndk-r29' 'build\cmake\android.toolchain.cmake'
Install-MaoDependency 'go.zip' 'D32FAC0B088B92C35DF5C230FD5E8A71F3B68C5196C5C53DD349CBCB989E1847' 'https://go.dev/dl/go1.27.5.windows-amd64.zip' 'go' 'go' 'bin\go.exe'
Install-MaoDependency 'mihomo-src.zip' '158224195FB642CFA4C048B10ACBC783852E87E0F46CDDF4AC9C9133997E5D2A' 'https://codeload.github.com/MetaCubeX/mihomo/zip/refs/tags/v1.19.35' 'mihomo-1.19.35' 'mihomo-1.19.35' 'go.mod'
$ending=@{
    'x86_64'='Linux-RHEL_9_4-Clang-Android-Android_ANY-X86_64'
    'arm64_v8a'='MacOS-MacOS_14-Clang-Android-Android_ANY-ARM64'
    'armv7'='Windows-Windows_11_24H2-Clang-Android-Android_ANY-ARMv7'
}
$hash=@{
    'x86_64'='6B1B00F9BBDBC60E6D2C834EE8871005896B135843E52EB2F4694BBC7EF8E9EE'
    'arm64_v8a'='234D3FA9F0917612E72311D6EF5547CB02241F64CD32EC15BEB23003632FDDD9'
    'armv7'='26E29EEEC09B09882EECE2C7C5A64F23EFD3BDDCDC6B52A0D8622C2CE2BED810'
}
foreach ($arch in $QtNames) {
    $repo="https://download.qt.io/online/qtsdkrepository/all_os/android/qt6_6102/qt6_6102_$arch/qt.qt6.6102.android_$arch"
    $url="$repo/6.10.2-0-202601261212qtbase-$($ending[$arch]).7z"
    Install-MaoDependency "qt-$arch.7z" $hash[$arch] $url "qt-$arch" '' 'include\QtCore\QString'
}
