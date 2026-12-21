#Requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Generator = 'Visual Studio 18 2026',
    [string]$QtPrefix,
    [switch]$Pack
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$build = Join-Path $PSScriptRoot 'build-native\static-msvc'
if (-not $QtPrefix) {
    & (Join-Path $PSScriptRoot 'build-static-qt.ps1')
    $QtPrefix = Join-Path $PSScriptRoot 'build-native\qt-static\sdk'
}
$QtPrefix = (Resolve-Path -LiteralPath $QtPrefix).ProviderPath
$qt = Join-Path $QtPrefix 'lib\cmake\Qt6'
& cmake.exe -S $PSScriptRoot -B $build -G $Generator -A x64 -DMAOLINK_STATIC=ON "-DCMAKE_PREFIX_PATH=$QtPrefix" "-DQt6_DIR=$qt"
if ($LASTEXITCODE -ne 0) { throw 'Static CMake configuration failed.' }
& cmake.exe --build $build --config Release --target Standalone --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Static build failed.' }

$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') -Encoding UTF8
$version = ($cache -match '^CMAKE_PROJECT_VERSION:STATIC=')[0].Split('=')[1]
$linker = ($cache -match '^CMAKE_LINKER:FILEPATH=')[0].Split('=')[1]
$dumpbin = Join-Path (Split-Path -Parent $linker) 'dumpbin.exe'
$destination = Join-Path $PSScriptRoot "dist\$version-standalone"
$binaries = [ordered]@{}
foreach ($edition in @('full','lite')) {
    $exe = Join-Path $build "$edition\Release\MaoLink.exe"
    if ([Diagnostics.FileVersionInfo]::GetVersionInfo($exe).FileVersion -ne "$version.0") {
        throw "Unexpected version in $exe"
    }
    $imports = & $dumpbin /nologo /dependents $exe
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $exe" }
    $dlls = @($imports | ForEach-Object { if ($_ -match '^\s+([\w.-]+\.dll)\s*$') { $Matches[1] } })
    if (-not $dlls.Count) { throw 'Missing PE import list.' }
    foreach ($dll in $dlls) {
        if ($dll -match '^(Qt[0-9]|MSVCP[0-9]|VCRUNTIME|CONCRT|api-ms-win-crt)' -or
            ($dll -notmatch '^api-ms-win-(core|shcore)-' -and
             -not (Test-Path -LiteralPath (Join-Path ([Environment]::SystemDirectory) $dll) -PathType Leaf))) {
            throw "Unexpected shared library in $edition edition: $dll"
        }
    }
    # Run a single copy outside the build tree. No Qt plugins or local runtime DLLs.
    $dir = Join-Path $build ("verify-" + [guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($dir)
    $isolated = Join-Path $dir 'MaoLink.exe'
    Copy-Item -LiteralPath $exe -Destination $isolated
    $saved = @{}
    foreach ($key in @('PATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QT_QPA_PLATFORM')) {
        $saved[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
    }
    try {
        $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
        $env:QT_PLUGIN_PATH = $env:QT_QPA_PLATFORM_PLUGIN_PATH = $env:QT_QPA_PLATFORM = $null
        $process = Start-Process -FilePath $isolated -WorkingDirectory $dir -ArgumentList '--self-test' -WindowStyle Hidden -PassThru
        if (-not $process.WaitForExit(90000)) {
            $process.Kill()
            throw "$edition self-test timed out."
        }
        if ($process.ExitCode -ne 0) { throw "$edition self-test exit $($process.ExitCode)." }
        if (@(Get-ChildItem -LiteralPath $dir -Force).Count -ne 1) { throw 'Files created beside the EXE.' }
        $hash = (Get-FileHash -LiteralPath $isolated -Algorithm SHA256).Hash
        Write-Output ("{0} passed --self-test, {1:N2} MiB, SHA256 {2}" -f $edition, ((Get-Item -LiteralPath $isolated).Length / 1MB), $hash)
        $binaries[$edition] = @{Path=$exe; Hash=$hash}
    } finally {
        foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key],'Process') }
        Remove-Item -LiteralPath $isolated -Force
        [IO.Directory]::Delete($dir, $false)
    }
}
if ($Pack) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $checksums = @()
    foreach ($edition in $binaries.Keys) {
        $out = Join-Path $destination $edition
        $target = Join-Path $out 'MaoLink.exe'
        $zip = Join-Path $destination "MaoLink-$version-windows-x64-$edition.zip"
        foreach ($path in @((Join-Path $PSScriptRoot 'dist'),$destination,$out,$target,$zip)) {
            if ((Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Refusing to publish through a link: $path"
            }
        }
        [void][IO.Directory]::CreateDirectory($out)
        Copy-Item -LiteralPath $binaries[$edition].Path -Destination $target -Force
        if ((Get-FileHash -LiteralPath $target).Hash -ne $binaries[$edition].Hash) { throw "Publish failed: $target" }
        Write-Output $target
        # Package exactly the verified binary. Do not pick up local logs or unrelated files.
        $temp = Join-Path $destination ('.archive-' + [guid]::NewGuid().ToString('N') + '.zip')
        $archive = [IO.Compression.ZipFile]::Open($temp, [IO.Compression.ZipArchiveMode]::Create)
        try {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, $target, 'MaoLink.exe', [IO.Compression.CompressionLevel]::Optimal)
        } finally { $archive.Dispose() }
        $archive = [IO.Compression.ZipFile]::OpenRead($temp)
        try {
            $stream = $archive.GetEntry('MaoLink.exe').Open()
            try { $embedded = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
            finally { $stream.Dispose() }
            if ($archive.Entries.Count -ne 1 -or $embedded -ne $binaries[$edition].Hash) {
                throw "Invalid single-file archive: $temp"
            }
        } finally { $archive.Dispose() }
        if (Test-Path -LiteralPath $zip) { [IO.File]::Replace($temp,$zip,[System.Management.Automation.Language.NullString]::Value) }
        else { [IO.File]::Move($temp,$zip) }
        $checksums += "$($binaries[$edition].Hash)  $edition/MaoLink.exe"
        $checksums += "$((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash)  $([IO.Path]::GetFileName($zip))"
        Write-Output ("{0} ({1:N2} MiB)" -f $zip, ((Get-Item -LiteralPath $zip).Length / 1MB))
    }
    $manifest = Join-Path $destination 'SHA256SUMS.txt'
    if ((Test-Path -LiteralPath $manifest) -and ((Get-Item -LiteralPath $manifest -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing to publish checksums through a link: $manifest"
    }
    Set-Content -LiteralPath $manifest -Value $checksums -Encoding Ascii
}
