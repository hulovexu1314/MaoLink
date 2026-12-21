#requires -Version 7.2
# Run in a separate PowerShell process, from the temporary ASCII drive used by build-android.ps1.
param([Parameter(Mandatory)][string]$Targets, [int]$Jobs=6, [switch]$Fetch)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath '.').ProviderPath
$base=(Resolve-Path -LiteralPath '..\work\maolink-build').ProviderPath
$work="$base\concord"
$source="$work\src\concord-0.1.1-3"
$ndk="$base\ndk\android-ndk-r29"
$llvm="$ndk\toolchains\llvm\prebuilt\windows-x86_64"
$env:RUSTUP_HOME="$env:LOCALAPPDATA\MaoLinkBuild\rustup"
$env:CARGO_HOME="$env:LOCALAPPDATA\MaoLinkBuild\cargo"
$env:RUSTUP_TOOLCHAIN='1.100.0'
$env:PATH="$llvm\bin;$base\go\bin;$env:USERPROFILE\.cargo\bin;$env:PATH"
$env:ANDROID_NDK_HOME=$ndk
$env:ANDROID_NDK_ROOT=$ndk
$env:LIBCLANG_PATH="$llvm\bin"
$env:BORING_BSSL_RUST_CPPLIB='c++_static'
# rustc canonicalizes selected linker inputs even under subst. Keep them in
# the same ASCII cache as Rust and preserve the NDK drive alias for Clang.
$env:CARGO_TARGET_DIR="$env:LOCALAPPDATA\MaoLinkBuild\concord-0.1.1-3\$($root[0])"
$env:CARGO_BUILD_JOBS="$Jobs"
$env:CMAKE_BUILD_PARALLEL_LEVEL="$Jobs"
$env:CARGO_PROFILE_RELEASE_LTO='thin'
$env:CARGO_NET_RETRY='4'
if (!$Fetch) { $env:CARGO_NET_OFFLINE='true' }
Get-Command rustup.exe,cargo.exe,perl.exe,nasm.exe,git.exe -ErrorAction Stop | Out-Null
New-Item -ItemType Directory -Path $work -Force | Out-Null

function Get-ConcordInput([string]$Name,[string]$Url,[string]$Hash) {
    $file="$work\$Name"
    if (!(Test-Path -LiteralPath $file)) {
        if (!$Fetch) { throw "Missing $Name. Use build-android.ps1 -Fetch." }
        $download="$file.$([guid]::NewGuid().ToString('N')).part"
        try {
            Invoke-WebRequest -Uri $Url -OutFile $download -MaximumRetryCount 3
            if ((Get-FileHash -LiteralPath $download).Hash -ne $Hash) { throw "Bad digest for $Name" }
            Move-Item -LiteralPath $download -Destination $file
        } finally {
            if (Test-Path -LiteralPath $download) {Remove-Item -LiteralPath $download}
        }
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $Hash) { throw "Bad digest for $Name" }
    return $file
}
$archive=Get-ConcordInput 'concord-0.1.1-3.zip' 'https://codeload.github.com/concord-net/concord/zip/refs/tags/v0.1.1%2B3' '94CEF3BD097FB5EB239FE9EE2167B0202722994A6213450A1D48FD2746C3A6C0'
$roots=Get-ConcordInput 'cacert-2026-09-25.pem' 'https://curl.se/ca/cacert-2026-09-25.pem' 'A41B5D356AEA97A529FE27E0F7316D2F9D946D75927476CF9CF1B90637D00505'
$abiMap=@{'arm64-v8a'='aarch64-linux-android';'armeabi-v7a'='armv7-linux-androideabi';'x86_64'='x86_64-linux-android'}
$abis=$Targets.Split(',')
foreach ($abi in $abis) {if (!$abiMap.ContainsKey($abi)) {throw 'Invalid Android ABI'}}
if ($Fetch) {
    $rustTargets=($abis|ForEach-Object {$abiMap[$_]}) -join ','
    rustup.exe toolchain install $env:RUSTUP_TOOLCHAIN --profile minimal --no-self-update --component rustfmt --target $rustTargets
    if ($LASTEXITCODE) { throw 'Cannot prepare Android Rust toolchain' }
}

# boring-sys uses formatted bindgen output to identify an anonymous enum on x86_64.
rustfmt.exe --version
if ($LASTEXITCODE) {throw 'The isolated Rust toolchain needs rustfmt. Run with -Fetch.'}

# Prepare only the pinned staging tree. All dependency versions and checksums remain locked.
$hostDir="$source\bins\android\src\bin"
$stamp="$source\.maolink-staged"
$revision=(Get-FileHash -LiteralPath $PSCommandPath).Hash
if (!(Test-Path -LiteralPath $stamp) -or (Get-Content -LiteralPath $stamp -Raw).Trim() -ne $revision) {
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,"$work\src",$true)
    Copy-Item -LiteralPath $roots -Destination "$source\assets\ca-certificates.crt" -Force
    New-Item -ItemType Directory -Path $hostDir -Force | Out-Null
    $manifest="$source\bins\android\Cargo.toml"
    $deps=@('concord-api','concord-controller','concord-proto','tokio-util')
    $items=($deps|ForEach-Object {"$_ = { workspace = true }"}) -join "`n"
    $doc=[IO.File]::ReadAllText($manifest)
    if (!$doc.Contains('[dev-dependencies]')) {throw 'Unexpected Concord Android manifest'}
    [IO.File]::WriteAllText($manifest,$doc.Replace('[dev-dependencies]',$items).Replace('["cdylib", "rlib"]','["rlib"]'))
    # The wrapper is a PIE executable. Drop linker directives for the unused cdylib.
    $buildScript="$source\bins\android\build.rs"
    $lines=[IO.File]::ReadAllLines($buildScript) | Where-Object {$_ -notmatch 'rustc-cdylib-link-arg'}
    [IO.File]::WriteAllLines($buildScript,[string[]]$lines)
    $lock="$source\Cargo.lock"
    $doc=[IO.File]::ReadAllText($lock)
    $start=$doc.IndexOf('name = "concord-android"')
    $i=$doc.IndexOf("dependencies = [`n",$start)+"dependencies = [`n".Length
    $j=$doc.IndexOf("`n]",$i)
    $packages=@($doc.Substring($i,$j-$i).Split("`n"))+@($deps|ForEach-Object {' "'+$_+'",'})
    [Array]::Sort($packages,[StringComparer]::Ordinal)
    [IO.File]::WriteAllText($lock,$doc.Substring(0,$i)+($packages -join "`n")+$doc.Substring($j))
    # Text profiles arrive on a private socket. Treat them as already loaded
    # to prevent Concord's standalone reload path from writing config.yaml.
    $file="$source\crates\engine\src\engine\source.rs"
    $doc=[IO.File]::ReadAllText($file)
    $before='self.replacement(&home, bytes, None, None, false)'
    if (!$doc.Contains($before)) {throw 'Unexpected Concord profile loader'}
    [IO.File]::WriteAllText($file,$doc.Replace($before,$before.Replace('false','true')))
    Set-Content -LiteralPath $stamp -Value $revision -Encoding ascii
}
$hostSource="$root\android\concord\main.rs"
$binSource="$hostDir\maolink.rs"
if (!(Test-Path -LiteralPath $binSource) -or (Get-FileHash -LiteralPath $hostSource).Hash -ne (Get-FileHash -LiteralPath $binSource).Hash) {
    Copy-Item -LiteralPath $hostSource -Destination $binSource -Force
}

foreach ($abi in $abis) {
    Write-Host "Concord v0.1.1+3 ($abi)"
    $target=$abiMap[$abi]
    $triple=if($abi -eq 'armeabi-v7a'){'armv7a-linux-androideabi'}else{$target}
    $targetName=$triple+'28'
    $ut=$target.Replace('-','_')
    $ct="CARGO_TARGET_"+$ut.ToUpperInvariant()
    $toolchain="$work\$abi.cmake"
    @("set(ANDROID_ABI ""$abi"")","set(ANDROID_PLATFORM ""android-28"")","include(""$($ndk.Replace('\','/'))/build/cmake/android.toolchain.cmake"")") | Set-Content -Path $toolchain -Encoding ascii
    # cmake-rs can override the NDK's API suffix. Keep the versioned target last.
    $vars=@{
        "CC_$ut"="$llvm\bin\clang.exe --target=$targetName"
        "CXX_$ut"="$llvm\bin\clang++.exe --target=$targetName"
        "AR_$ut"="$llvm\bin\llvm-ar.exe"
        "RANLIB_$ut"="$llvm\bin\llvm-ranlib.exe"
        "CFLAGS_$ut"="-DNDEBUG --target=$targetName"
        "CXXFLAGS_$ut"="-DNDEBUG --target=$targetName"
        "CMAKE_GENERATOR_$ut"='Ninja'
        "CMAKE_TOOLCHAIN_FILE_$ut"=$toolchain
        "BINDGEN_EXTRA_CLANG_ARGS_$ut"="--sysroot=$($llvm.Replace('\','/'))/sysroot --target=$targetName"
        "$($ct)_LINKER"="$llvm\bin\clang.exe"
        "$($ct)_RUSTFLAGS"="-C link-arg=--target=$targetName -C link-arg=-no-canonical-prefixes -C link-arg=-Wl,-z,max-page-size=16384"
    }
    foreach($pair in $vars.GetEnumerator()){[Environment]::SetEnvironmentVariable($pair.Key,$pair.Value,'Process')}
    Push-Location $source
    try {
        cargo.exe build --locked --release --target $target -p concord-android --bin maolink
        if ($LASTEXITCODE) {throw "Concord build failed for $abi"}
    } finally {Pop-Location}
    Copy-Item -LiteralPath "$env:CARGO_TARGET_DIR\$target\release\maolink" -Destination "$base\maolink-concord-$abi.so" -Force
}
