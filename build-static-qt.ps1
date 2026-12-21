#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateRange(1, 10)][int]$Jobs = 10,
    [string]$WorkDir,
    [string]$Python,
    [string]$VcVars64
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = Join-Path $PSScriptRoot 'build-native\qt-static'
$cache = Join-Path $root 'cache'
$sdk = Join-Path $root 'sdk'
$version = '6.8.3'
$hashes = [ordered]@{
    qtbase = '56001b905601bb9023d399f3ba780d7fa940f3e4861e496a7c490331f49e0b80'
    qtsvg  = '35eb516460f00f264eb504baa253432384351cf23fb9980a5857190e8deef438'
}

function Test-StaticQt {
    param([string]$Prefix)
    foreach ($module in 'Core', 'Gui', 'Widgets', 'Concurrent', 'Svg') {
        foreach ($file in "lib\Qt6$module.lib", "lib\cmake\Qt6$module\Qt6${module}Config.cmake") {
            if (-not (Test-Path -LiteralPath (Join-Path $Prefix $file) -PathType Leaf)) { return $false }
        }
    }
    foreach ($file in 'lib\cmake\Qt6\Qt6Config.cmake', 'plugins\platforms\qwindows.lib',
        'plugins\platforms\qoffscreen.lib', 'bin\rcc.exe') {
        if (-not (Test-Path -LiteralPath (Join-Path $Prefix $file) -PathType Leaf)) { return $false }
    }
    return $true
}

function Invoke-QtTool {
    param([string]$Program, [string[]]$Arguments, [string]$Log)
    if ($Log) {
        Write-Host "Running $Program $Arguments (log $Log)"
        & $Program @Arguments > $Log
    } else {
        & $Program @Arguments
    }
    if ($LASTEXITCODE -ne 0) {
        if ($Log) { Get-Content -LiteralPath $Log -Tail 25 | Out-Host }
        throw "$Program failed (exit code $LASTEXITCODE)"
    }
}

$stamp = Join-Path $sdk "qt-$version-msvc-x64-mt-release.txt"
if ((Test-Path -LiteralPath $stamp -PathType Leaf) -and (Test-StaticQt $sdk)) {
    Write-Host "Using static Qt $version in $sdk"
    return
}
$cmake = (Get-Command cmake.exe).Source
$null = Get-Command ninja.exe, curl.exe, tar.exe
if (-not $VcVars64) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VcVars64 = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Auxiliary\Build\vcvars64.bat'
}
if (-not $VcVars64 -or -not (Test-Path -LiteralPath $VcVars64 -PathType Leaf)) {
    throw 'Install the MSVC x64 tools or specify -VcVars64.'
}
if (-not $Python) {
    $Python = (Get-Command python.exe -ErrorAction SilentlyContinue | Where-Object Source -NotLike '*\WindowsApps\*' | Select-Object -First 1 -ExpandProperty Source)
    if (-not $Python) {
        $Python = Join-Path $env:USERPROFILE '.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
    }
}
if (-not (Test-Path -LiteralPath $Python -PathType Leaf)) { throw 'Specify a Python 3 executable with -Python.' }

# syncqt resolves drive mappings to physical paths before writing include files.
# Keep the build in a short ASCII path, then copy the relocatable SDK into the project.
$temporary = -not $WorkDir
if ($temporary) {
    $WorkDir = Join-Path ([IO.Path]::GetTempPath()) ('MaoLinkQt683-' + [guid]::NewGuid().ToString('N').Substring(0, 10))
    if (Test-Path -LiteralPath $WorkDir) { throw "Temporary folder already exists: $WorkDir" }
}
$WorkDir = [IO.Path]::GetFullPath($WorkDir)
if ($WorkDir -notmatch '^[A-Za-z]:\\[A-Za-z0-9_.\\-]+$' -or $WorkDir.Length -gt 70) {
    throw 'Specify a short ASCII build directory with -WorkDir, e.g. D:\MaoLinkQt683.'
}
Write-Host "Building static Qt $version in $WorkDir"
foreach ($folder in $cache, "$WorkDir\temp", "$WorkDir\build-base", "$WorkDir\build-svg") {
    [void][IO.Directory]::CreateDirectory($folder)
}
foreach ($module in $hashes.Keys) {
    $name = "$module-everywhere-src-$version.tar.xz"
    $archive = Join-Path $cache $name
    if (-not (Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $hashes[$module]) {
        Invoke-QtTool 'curl.exe' @('-fSL', '--retry', '3', '--proto', '=https', '--proto-redir', '=https',
            '-o', $archive, "https://download.qt.io/archive/qt/6.8/$version/submodules/$name")
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $hashes[$module]) {
        throw "Invalid SHA-256 for $name"
    }
    Invoke-QtTool 'tar.exe' @('-xf', $archive, '-C', $WorkDir)
}

$previous = [Environment]::GetEnvironmentVariables('Process')
Push-Location -LiteralPath "$WorkDir\build-base"
try {
    $vars = & $env:ComSpec /d /c ('call "' + $VcVars64 + '" >nul && set')
    if ($LASTEXITCODE -ne 0) { throw 'MSVC x64 environment setup failed.' }
    foreach ($entry in $vars) {
        if ($entry -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
    }
    $env:PATH = (Split-Path -Parent $cmake) + ';' + (Split-Path -Parent $Python) + ';' + $env:PATH
    $env:CMAKE_GENERATOR = 'Ninja'
    $env:CC = $env:CXX = 'cl'
    $env:PYTHONUTF8 = '1'
    $env:VSLANG = '1033'
    $env:TMP = $env:TEMP = "$WorkDir\temp"
    $prefix = "$WorkDir\sdk".Replace('\', '/')
    $options = @('--', '-DCMAKE_POLICY_VERSION_MINIMUM=3.5',
        '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl', '-DCMAKE_BUILD_TYPE=Release')
    $baseOptions = @('-prefix', $prefix, '-static', '-static-runtime', '-feature-relocatable',
        '-release', '-optimize-size', '-opensource', '-confirm-license', '-no-opengl', '-no-feature-sql',
        '-no-feature-network', '-no-feature-printsupport', '-no-feature-testlib', '-no-feature-xml',
        '-no-feature-qmake', '-no-dbus', '-no-icu', '-no-openssl', '-no-feature-zstd', '-qt-zlib',
        '-qt-libpng', '-qt-freetype', '-qt-harfbuzz', '-qt-pcre', '-no-libjpeg', '-no-feature-vulkan',
        '-feature-direct2d', '-feature-direct2d1_1', '-nomake', 'examples', '-nomake', 'tests')
    Invoke-QtTool "$WorkDir\qtbase-everywhere-src-$version\configure.bat" ($baseOptions + $options)
    Invoke-QtTool $cmake @('--build', '.', '--parallel', $Jobs) "$WorkDir\build.log"
    Invoke-QtTool $cmake @('--install', '.') "$WorkDir\install.log"
    Set-Location -LiteralPath "$WorkDir\build-svg"
    $svgSource = "$WorkDir\qtsvg-everywhere-src-$version".Replace('\', '/')
    Invoke-QtTool "$prefix/bin/qt-configure-module.bat" (@($svgSource) + $options +
        @('-DQT_BUILD_TESTS=OFF', '-DQT_BUILD_EXAMPLES=OFF', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded'))
    Invoke-QtTool $cmake @('--build', '.', '--parallel', $Jobs) "$WorkDir\build-svg.log"
    Invoke-QtTool $cmake @('--install', '.') "$WorkDir\install-svg.log"
    if (-not (Test-StaticQt $prefix)) { throw 'Incomplete static Qt installation.' }
    [void][IO.Directory]::CreateDirectory($sdk)
    Get-ChildItem -LiteralPath $prefix -Force | Copy-Item -Destination $sdk -Recurse -Force
    foreach ($module in $hashes.Keys) {
        $dir = Join-Path $sdk "licenses\$module"
        [void][IO.Directory]::CreateDirectory($dir)
        Get-ChildItem -LiteralPath "$WorkDir\$module-everywhere-src-$version\LICENSES" -File |
            Copy-Item -Destination $dir -Force
    }
    if (-not (Test-StaticQt $sdk)) { throw "Incomplete static Qt SDK in $sdk" }
    Set-Content -LiteralPath $stamp -Value "Qt $version /MT x64 Release" -Encoding Ascii
} finally {
    Pop-Location
    foreach ($name in [Environment]::GetEnvironmentVariables('Process').Keys) {
        if ([Environment]::GetEnvironmentVariable($name, 'Process') -cne $previous[$name]) {
            [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
        }
    }
}
if ($temporary) {
    $resolved = (Resolve-Path -LiteralPath $WorkDir).ProviderPath
    if ((Split-Path -Parent $resolved) -eq ([IO.Path]::GetTempPath()).TrimEnd('\') -and
        (Split-Path -Leaf $resolved) -match '^MaoLinkQt683-[a-f0-9]{10}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
Write-Host "Static Qt $version installed in $sdk"
