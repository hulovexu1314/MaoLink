#requires -Version 7.2
# Run through build-android.ps1, which restores the environment on exit.
param([string]$Version,[string]$Target,[string[]]$Abis,[hashtable]$QtFor,[int]$Jobs,[switch]$Fetch,
      [ValidatePattern('^(?:[A-Za-z0-9][A-Za-z0-9_-]{0,39})?$')][string]$PackageLabel='')
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath '.').ProviderPath
$base=(Resolve-Path -LiteralPath '..\work\maolink-build').ProviderPath
$main=Join-Path $root 'android\app\src\main'
$tools=Join-Path $base 'sdk\build-tools\36.0.0'
$platform=Join-Path $base 'sdk\platforms\android-36\android.jar'
$java=Join-Path $base 'jdk\jdk-17.0.21.1+2\bin'
$out=Join-Path $base 'android-package'
$dest=Join-Path $root "dist\$version-android"
if ($PackageLabel) { $dest += "-$PackageLabel" }
$ndk=Join-Path $base 'ndk\android-ndk-r29'
$llvm=Join-Path $ndk 'toolchains\llvm\prebuilt\windows-x86_64'
$go=Join-Path $base 'go\bin\go.exe'
$env:GOPATH=Join-Path $base 'gopath'
$env:GOCACHE=Join-Path $base 'gocache'
$env:GOTMPDIR=Join-Path $base 'temp'
if (!$Fetch) { $env:GOPROXY='off' }
$env:GOOS='android'
$env:GOARM='7'
$env:CGO_ENABLED='1'
$env:PATH="$llvm\bin;$env:PATH"
foreach ($folder in @($dest,$env:GOTMPDIR,$out)) {New-Item -ItemType Directory -Path $folder -Force|Out-Null}
function Invoke-MaoTool([string]$File, [string[]]$Options) {
    & $File @Options
    if ($LASTEXITCODE -ne 0) { throw "Tool failed ($LASTEXITCODE) $File" }
}

# Keep Rust/NDK cross-compilation settings out of the C++ and Go builds.
$rustArgs=@('-NoProfile','-File',"$root\scripts\android-concord.ps1",'-Targets',($Abis -join ','),'-Jobs',"$Jobs")
if ($Fetch) { $rustArgs+='-Fetch' }
Invoke-MaoTool 'pwsh.exe' $rustArgs
$native=@{}
foreach ($abi in $Abis) {
    $qt=Join-Path $base "qt-$($QtFor[$abi])"
    $build=Join-Path $base "mobile-$abi"
    $cmakeCache=Join-Path $build 'CMakeCache.txt'
    if (Test-Path -LiteralPath $cmakeCache) {
        $sourceDir=(Get-Content -LiteralPath $cmakeCache | Where-Object { $_ -match '^CMAKE_HOME_DIRECTORY:INTERNAL=' }) -replace '.*=',''
        if ($sourceDir -ne "$root\android".Replace('\','/')) { $build="$build-$($root.Substring(0,1))" }
    }
    $native[$abi]=$build
    Write-Host "C++ / Qt Core ($abi)"
    Invoke-MaoTool 'cmake.exe' @('-S',"$root\android",'-B',$build,'-G','Ninja',
        "-DCMAKE_TOOLCHAIN_FILE=$ndk\build\cmake\android.toolchain.cmake","-DANDROID_ABI=$abi",
        '-DANDROID_PLATFORM=android-28','-DANDROID_STL=c++_shared','-DCMAKE_BUILD_TYPE=Release',"-DQT_MOBILE=$qt")
    Invoke-MaoTool 'cmake.exe' @('--build',$build,'--target','maolink','--parallel',"$Jobs")

    $arch=@{'arm64-v8a'='arm64';'armeabi-v7a'='arm';'x86_64'='amd64'}[$abi]
    $triple=@{'arm64-v8a'='aarch64-linux-android';'armeabi-v7a'='armv7a-linux-androideabi';'x86_64'='x86_64-linux-android'}[$abi]
    $env:GOARCH=$arch
    $env:CC="clang.exe --target=$($triple)26"
    $env:CXX="clang++.exe --target=$($triple)26"
    Write-Host "Mihomo v1.19.35 ($abi)"
    Push-Location "$base\mihomo-1.19.35"
    try {
        Invoke-MaoTool $go @('build','-mod=readonly','-p',"$Jobs",'-tags','with_gvisor,cmfa,no_tailscale',
            '-trimpath','-buildvcs=false','-ldflags',
            '-s -w -buildid= -X github.com/metacubex/mihomo/constant.Version=v1.19.35 -extldflags=-Wl,-z,max-page-size=16384',
            '-o',"$base\maolink-engine-$arch.so","$root\android\engine\main.go")
    } finally { Pop-Location }
}

# Isolate generated resources, classes and dex files from earlier builds.
$stage=Join-Path $out ('staging-'+[Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
$out=$stage
& "$root\scripts\android-assets.ps1" -Output $out -Qt "$base\qt-$($QtFor[$Abis[0]])"
$classes=Join-Path $out 'classes'
foreach ($sub in @('classes','gen','dex')) {New-Item -ItemType Directory -Path (Join-Path $out $sub) -Force|Out-Null}
Invoke-MaoTool "$tools\aapt2.exe" @('compile','--dir',"$main\res",'-o',"$out\main.zip")
Invoke-MaoTool "$tools\aapt2.exe" @('compile','--dir',"$out\res",'-o',"$out\art.zip")
Invoke-MaoTool "$tools\aapt2.exe" @('link','-I',$platform,'--manifest',"$main\AndroidManifest.xml",'--java',"$out\gen",'-o',"$out\resources.apk","$out\main.zip","$out\art.zip")
$files=@(Get-ChildItem -LiteralPath "$main\java","$out\gen" -Recurse -File -Filter '*.java'|ForEach-Object { $_.FullName })
Invoke-MaoTool "$java\javac.exe" (@('-J-Duser.language=en','-J-Dfile.encoding=UTF-8','-encoding','UTF-8','-source','8','-target','8','-bootclasspath',"$platform;$tools\core-lambda-stubs.jar",'-g:none','-d',$classes)+$files)
Invoke-MaoTool "$java\jar.exe" @('--create','--file',"$out\classes.jar",'-C',$classes,'.')
Invoke-MaoTool "$java\java.exe" @('-cp',"$tools\lib\d8.jar",'com.android.tools.r8.D8','--release','--lib',$platform,'--min-api','28','--output',"$out\dex","$out\classes.jar")
$llvm=Join-Path $base 'ndk\android-ndk-r29\toolchains\llvm\prebuilt\windows-x86_64'
$localKey=Join-Path $base 'MaoLink-local.p12'
$keystore=$env:MAOLINK_ANDROID_KEYSTORE
$keyalias=$env:MAOLINK_ANDROID_ALIAS
if (!$keystore) {
    $keystore=$localKey
    $keyalias='maolink-local'
    $env:MAOLINK_LOCAL_STORE_PASSWORD='android'
    if (!(Test-Path -LiteralPath $keystore)) {
        Invoke-MaoTool "$java\keytool.exe" @('-genkeypair','-storetype','PKCS12','-keystore',$keystore,'-alias',$keyalias,
            '-keyalg','RSA','-keysize','3072','-validity','10000','-storepass:env','MAOLINK_LOCAL_STORE_PASSWORD',
            '-dname','CN=MaoLink Local Build,OU=Development,O=MaoLink')
    }
    $password='env:MAOLINK_LOCAL_STORE_PASSWORD'
} else {
    if (!$keyalias -or !$env:MAOLINK_ANDROID_STORE_PASSWORD) {throw 'Missing MAOLINK_ANDROID_ALIAS or MAOLINK_ANDROID_STORE_PASSWORD'}
    $password='env:MAOLINK_ANDROID_STORE_PASSWORD'
}
function Write-MaoApk([string[]]$Architectures,[string]$Name) {
    $apk=Join-Path $out "$Name-raw.apk"
    Copy-Item -LiteralPath "$out\resources.apk" -Destination $apk -Force
    $zip=[System.IO.Compression.ZipFile]::Open($apk,[System.IO.Compression.ZipArchiveMode]::Update)
    try {
        function Add-MaoArchiveFile([string]$from,[string]$entry) {
            [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$from,$entry,[System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
        }
        # aapt2 on Windows can emit backslashes in nested asset names.
        foreach ($file in (Get-ChildItem -LiteralPath "$out\assets" -File -Recurse)) {
            $target=[System.IO.Path]::GetRelativePath($out,$file.FullName).Replace('\','/')
            Add-MaoArchiveFile $file.FullName $target
        }
        foreach ($dex in (Get-ChildItem -LiteralPath "$out\dex" -File -Filter "classes*.dex")) { Add-MaoArchiveFile $dex.FullName $dex.Name }
        foreach ($abi in $Architectures) {
            $arch=@{'arm64-v8a'='arm64';'armeabi-v7a'='arm';'x86_64'='amd64'}[$abi]
            $triple=@{'arm64-v8a'='aarch64-linux-android';'armeabi-v7a'='arm-linux-androideabi';'x86_64'='x86_64-linux-android'}[$abi]
            $qtName=@{'arm64-v8a'='arm64_v8a';'armeabi-v7a'='armv7';'x86_64'='x86_64'}[$abi]
            $lib="lib/$abi"
            Invoke-MaoTool "$llvm\bin\llvm-strip.exe" @('--strip-unneeded','-o',"$out\maolink-$abi.so","$($native[$abi])\libmaolink.so")
            Add-MaoArchiveFile "$out\maolink-$abi.so" "$lib/libmaolink.so"
            Add-MaoArchiveFile "$base\maolink-engine-$arch.so" "$lib/libmihomo.so"
            Add-MaoArchiveFile "$base\maolink-concord-$abi.so" "$lib/libconcord.so"
            Add-MaoArchiveFile "$base\qt-$qtName\lib\libQt6Core_$abi.so" "$lib/libQt6Core_$abi.so"
            Add-MaoArchiveFile "$llvm\sysroot\usr\lib\$triple\libc++_shared.so" "$lib/libc++_shared.so"
        }
    } finally { $zip.Dispose() }
    $final=Join-Path $out "$Name.apk"
    Invoke-MaoTool "$tools\zipalign.exe" @('-P','16','-f','4',$apk,"$out\$Name-aligned.apk")
    $sign=@('-jar',"$tools\lib\apksigner.jar",'sign','--ks',$keystore,'--ks-key-alias',$keyalias,
        '--ks-pass',$password,'--v4-signing-enabled','false','--out',$final)
    if ($env:MAOLINK_ANDROID_KEY_PASSWORD -and $keystore -ne $localKey) { $sign+=@('--key-pass','env:MAOLINK_ANDROID_KEY_PASSWORD') }
    Invoke-MaoTool "$java\java.exe" ($sign+"$out\$Name-aligned.apk")
    Invoke-MaoTool "$tools\zipalign.exe" @('-c','-P','16','4',$final)
    Invoke-MaoTool "$java\java.exe" @('-jar',"$tools\lib\apksigner.jar",'verify','--verbose','--print-certs',$final)
    $meta=(& "$tools\aapt.exe" dump badging $final) -join "\n"
    if ($LASTEXITCODE -or $meta -notmatch "package: name='io.maolink.app'" -or
            $meta -notmatch "versionName='$version'" -or $meta -match 'application-debuggable') {throw 'Invalid package metadata'}
    foreach ($abi in $Architectures) { if (!$meta.Contains("'$abi'")) {throw "APK missing $abi"} }
    Copy-Item -LiteralPath $final -Destination (Join-Path $dest "$Name.apk") -Force
}

$stem="MaoLink-$version-android"
if ($Target -in 'all','universal') {Write-MaoApk $Abis "$stem-universal"}
if ($Target -eq 'all') {Write-MaoApk @('arm64-v8a') "$stem-arm64-v8a"}
elseif ($Target -ne 'universal') {Write-MaoApk @($Target) "$stem-$Target"}
$summary=Get-ChildItem -LiteralPath $dest -File -Filter "$stem-*.apk" | Sort-Object Name | ForEach-Object {
    "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant())  $($_.Name)"
}
$summary | Set-Content -LiteralPath "$dest\SHA256SUMS.txt" -Encoding ascii
$summary | Write-Host
$check=(Resolve-Path -LiteralPath $stage).ProviderPath
$allowed=(Resolve-Path -LiteralPath "$base\android-package").ProviderPath.TrimEnd('\')+'\'
if ($check.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase) -and
        [IO.Path]::GetFileName($check) -match '^staging-[a-f0-9]{32}$' -and
        !((Get-Item -LiteralPath $check).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    Remove-Item -LiteralPath $check -Recurse -Force
}
