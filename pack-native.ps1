#Requires -Version 5.1
<#
Build the Release target first. Run from any working directory:
  pwsh -NoProfile -File .\pack-native.ps1 [-CheckOnly]
This script never starts the application, the core, or any network download.
#>
[CmdletBinding()]
param(
    [switch]$CheckOnly,
    [ValidatePattern('^(?:[A-Za-z0-9][A-Za-z0-9_-]{0,39})?$')][string]$PackageLabel = ''
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$version = '2.7.0'
$archiveName = "MaoLink-$version-windows-x64.zip"
$build = Join-Path $PSScriptRoot 'build-native\msvc'
$release = Join-Path $build 'Release'
$dist = Join-Path $PSScriptRoot 'dist'
$folderName = if ($PackageLabel) { "$version-$PackageLabel" } else { $version }
$inputs = [ordered]@{}
$hashes = @{}

function Assert-PlainDirectory([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force
    if (-not $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a directory without redirection: $Path"
    }
}

function Get-DistributionHash([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.PSIsContainer -or $item.Length -lt 1 -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a nonempty regular file: $Path"
    }
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Add-DistributionFile([string]$Name, [string]$Source, [string]$Expected = '') {
    if ($inputs.Contains($Name) -or $Name -notmatch '^(?:(?:core|licenses|platforms)/)?[A-Za-z0-9_-][A-Za-z0-9_.-]+$') {
        throw "Invalid or duplicate package member: $Name"
    }
    if ($Name -match '\.exe$' -and [IO.Path]::GetFileName($Name).Length -gt 15) {
        throw "Executable exceeds the short-name budget: $Name"
    }
    $hash = Get-DistributionHash $Source
    if ($Expected -and $Expected -ne $hash) { throw "SHA-256 mismatch: $Name" }
    if ($Name -match '\.(dll|exe)$') {
        $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($Source))
        try {
            if ($reader.ReadUInt16() -ne 0x5A4D) { throw "Missing PE header: $Name" }
            $reader.BaseStream.Position = 60
            $reader.BaseStream.Position = $reader.ReadUInt32()
            if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
                throw "Expected a Windows x64 executable: $Name"
            }
        } finally { $reader.Dispose() }
    }
    $inputs[$Name] = $Source
    $hashes[$Name] = $hash
}

# Only release files from the CMake output can enter the archive. These SHA-256
# values correspond to the project's Qt 6.8.3 MSVC x64 SDK, Mihomo, Concord and geo data.
$assets = [ordered]@{
    'Qt6Core.dll' = '0CC62E841959FB8F6D366EA116C6F6BBC273E30F0EF90D8AA2E4ADEB81FD63F8'
    'Qt6Gui.dll' = 'CA9F20D9B59D5BC321A87005B926B853EBCD6A2394823E14D3C8B5FC5702FA8C'
    'Qt6Widgets.dll' = 'D34EF78B3D3B5506EE8279CE6EFBFC263D773B74860AF76E66B0715346897A3A'
    'Qt6Concurrent.dll' = '1967EDF825A01350740017D223593CC86EA82DBF48F8BE41CBBC2226306A22F8'
    'Qt6Svg.dll' = 'EFAF94C5C757A430EC5B89FC209089B14171B5CCE945DB961C32264F1CC99F80'
    'platforms/qwindows.dll' = '12577A7C4F2230BBEA53F279573D7E3D1A08D631197855481E1E1580F61BB877'
    'core/mihomo.exe' = 'C9FD94DDD922BBF0151D046F3B3DB4F4BE02DA9F8BFC32CF288ACDE0CD507F27'
    'core/concord.exe' = 'F1F4BDC92FA0B06CF4CD639998FE8493A400C2288C431529C981D642D58D674B'
    'core/Country.mmdb' = '875730720C3FB8523F9A868D11A94E08041F9BC4487CB80D2D207497B76A9294'
    'core/geosite.dat' = 'F29EF6FA36CF87A34A9892F87CC9B27E37D162A1AFCA024FDD746B8CA3277729'
}
Assert-PlainDirectory $release
foreach ($dir in @('core','platforms')) { Assert-PlainDirectory (Join-Path $release $dir) }
$exe = Join-Path $release 'MaoLink.exe'
Add-DistributionFile 'MaoLink.exe' $exe
$digestFile = Join-Path $release 'generated\service_mode_digest.hpp'
if ((Get-Content -LiteralPath $digestFile -Raw) -notmatch 'MAOLINK_HOST_DIGEST "([a-f0-9]{64})"') { throw 'Missing service digest.' }
Add-DistributionFile 'MaoLinkSvc.exe' (Join-Path $release 'MaoLinkSvc.exe') $Matches[1]
$info = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
if ($info.ProductName -ne 'MaoLink' -or $info.FileVersion -ne "$version.0") { throw 'Unexpected MaoLink build version.' }
foreach ($name in $assets.Keys) {
    Add-DistributionFile $name (Join-Path $release $name) $assets[$name]
}

# Use the same Visual Studio toolset that linked this build. Never resolve
# runtime DLLs from System32, PATH, the developer's desktop or a debug redist.
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') -Raw -Encoding UTF8
if ($cache -notmatch '(?m)^CMAKE_LINKER:FILEPATH=([^\r\n]+)') { throw 'CMake did not record the linker.' }
$linker = [IO.Path]::GetFullPath($Matches[1])
if ($linker -notmatch '^(.+\\VC)\\Tools\\MSVC\\([0-9.]+)\\bin\\Hostx64\\x64\\link\.exe$') {
    throw 'Expected the Visual Studio x64 linker in CMakeCache.txt.'
}
$redist = Join-Path $Matches[1] ("Redist\MSVC\" + $Matches[2] + '\x64')
$crt = @(Get-ChildItem -LiteralPath $redist -Directory | Where-Object { $_.Name -match '^Microsoft\.VC14[0-9]\.CRT$' })
if ($crt.Count -ne 1) { throw "Expected one x64 app-local CRT directory in $redist" }
Assert-PlainDirectory $crt[0].FullName
$dumpbin = Join-Path ([IO.Path]::GetDirectoryName($linker)) 'dumpbin.exe'
$runtime = @('msvcp140.dll','msvcp140_1.dll','msvcp140_2.dll','msvcp140_atomic_wait.dll',
             'msvcp140_codecvt_ids.dll','vcruntime140.dll','vcruntime140_1.dll','vcruntime140_threads.dll',
             'concrt140.dll','vccorlib140.dll')
$pending = [Collections.Generic.Queue[string]]::new()
foreach ($name in $inputs.Keys) {
    if ($name -notlike 'core/*') { $pending.Enqueue($inputs[$name]) }
}
while ($pending.Count) {
    $binary = $pending.Dequeue()
    $dependencies = & $dumpbin /nologo /dependents $binary
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect dependencies of $binary" }
    foreach ($line in $dependencies) {
        $name = $line.Trim().ToLowerInvariant()
        if ($name -notmatch '^(qt6|msvcp14|vcruntime14|concrt14|vccorlib14).*\.dll$' -or $inputs.Contains($name)) { continue }
        if ($name -notin $runtime) { throw "Unrecognized runtime dependency: $name" }
        $source = Join-Path $crt[0].FullName $name
        Add-DistributionFile $name $source
        $pending.Enqueue($source)
    }
}

$notices = Join-Path $PSScriptRoot 'native\licenses'
Add-DistributionFile 'licenses/MaoLink.txt' (Join-Path $PSScriptRoot 'LICENSE')
Add-DistributionFile 'licenses/GPL-3.0.txt' (Join-Path $notices 'GPL-3.0.txt') '3972DC9744F6499F0F9B2DBF76696F2AE7AD8AF9B23DDE66D6AF86C9DFB36986'
Add-DistributionFile 'licenses/LGPL-3.0.txt' (Join-Path $notices 'LGPL-3.0.txt') 'EA7D049C7705DC13AFC202DD18E1827F3484F8212FD3FA7B82FC4A0C363432C9'
Add-DistributionFile 'licenses/Concord.txt' (Join-Path $notices 'Concord.txt')
Add-DistributionFile 'licenses/Wintun.txt' (Join-Path $notices 'Wintun.txt')
Add-DistributionFile 'licenses/flag-icons.txt' (Join-Path $notices 'flag-icons.txt')
Add-DistributionFile 'licenses/Qt-NOTICE.txt' (Join-Path $notices 'Qt-NOTICE.txt')
Add-DistributionFile 'licenses/Qt-Attributions.txt' (Join-Path $notices 'Qt-Attributions.txt')
Add-DistributionFile 'licenses/native-export.txt' (Join-Path $PSScriptRoot '..\native-export\licenses.txt')
Add-DistributionFile 'licenses/lucide.txt' (Join-Path $PSScriptRoot 'native\licenses\lucide.txt')
# Include the offline Windows guide in the ZIP. The repository homepage uses online screenshots.
Add-DistributionFile 'README.md' (Join-Path $PSScriptRoot 'docs\windows.md')
Add-DistributionFile 'subscription-formats.md' (Join-Path $PSScriptRoot 'docs\subscription-formats.md')
Write-Output "Verified $($inputs.Count) input files for MaoLink $version x64."
if ($CheckOnly) { return }

function New-PortableArchive([string]$Root) {
    $app = Join-Path $Root 'MaoLink'
    $zip = [IO.Compression.ZipFile]::Open((Join-Path $Root $archiveName), [IO.Compression.ZipArchiveMode]::Create)
    try {
        # A fixed timestamp and ordinal ordering make repeated packaging of the
        # same Release files deterministic on the same .NET runtime.
        $names = [string[]]$inputs.Keys
        [Array]::Sort($names, [StringComparer]::Ordinal)
        foreach ($name in $names) {
            $file = Join-Path $app $name
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
            [IO.File]::Copy($inputs[$name], $file, $false)
            if ((Get-DistributionHash $file) -ne $hashes[$name]) { throw "Copy failed: $name" }
            $entry = $zip.CreateEntry("MaoLink/$name", [IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime = [DateTimeOffset]::new(2020, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
            $output = $entry.Open()
            try {
                $inputFile = [IO.File]::OpenRead($file)
                try { $inputFile.CopyTo($output) } finally { $inputFile.Dispose() }
            } finally { $output.Dispose() }
        }
    } finally { $zip.Dispose() }
}

function Assert-PortableArchive([string]$Root, [hashtable]$Expected) {
    # An existing output may be replaced only if it is an intact prior package.
    # Files edited by the user, unrecognized files or links stop publication.
    Assert-PlainDirectory $Root
    $app = Join-Path $Root 'MaoLink'
    $archive = Join-Path $Root $archiveName
    $members = @{}
    foreach ($name in $inputs.Keys) { $members["MaoLink/$name"] = $true }
    foreach ($path in @('MaoLink','MaoLink/core','MaoLink/licenses','MaoLink/platforms',$archiveName)) { $members[$path] = $true }
    foreach ($folder in @('','MaoLink','MaoLink/core','MaoLink/licenses','MaoLink/platforms')) {
        $dir = if ($folder) { Join-Path $Root $folder } else { $Root }
        Assert-PlainDirectory $dir
        foreach ($item in Get-ChildItem -LiteralPath $dir -Force) {
            $relative = if ($folder) { "$folder/$($item.Name)" } else { $item.Name }
            if (-not $members.ContainsKey($relative) -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                throw "Unexpected package content. Preserving $Root"
            }
        }
    }
    $zip = [IO.Compression.ZipFile]::OpenRead($archive)
    try {
        $seen = @{}
        foreach ($entry in $zip.Entries) {
            if (-not $entry.FullName.StartsWith('MaoLink/', [StringComparison]::Ordinal)) { throw 'Unexpected ZIP path.' }
            $name = $entry.FullName.Substring(8)
            if (-not $inputs.Contains($name) -or $seen.ContainsKey($name)) { throw "Unexpected ZIP member: $name" }
            $seen[$name] = $true
            $file = Join-Path $app $name
            if ($entry.Length -ne (Get-Item -LiteralPath $file).Length) { throw "ZIP size mismatch: $name" }
            $stream = $entry.Open()
            try { $hash = (Get-FileHash -Algorithm SHA256 -InputStream $stream).Hash }
            finally { $stream.Dispose() }
            if ($hash -ne (Get-DistributionHash $file) -or ($Expected.Count -and $hash -ne $Expected[$name])) {
                throw "ZIP or folder content differs for $name. Preserving $Root"
            }
        }
        if ($seen.Count -ne $inputs.Count) { throw "Incomplete portable archive in $Root" }
    } finally { $zip.Dispose() }
}

function Remove-TemporaryDistribution([string]$Root) {
    Assert-PlainDirectory $Root
    $full = (Resolve-Path -LiteralPath $Root).ProviderPath
    if ([IO.Path]::GetDirectoryName($full) -ne $dist -or [IO.Path]::GetFileName($full) -notmatch '^\.native-(stage|old)-[a-f0-9]{32}$') {
        throw "Unexpected temporary directory: $Root"
    }
    # Never recursively remove anything. Only delete the exact generated members.
    foreach ($name in @('MaoLink','MaoLink/core','MaoLink/licenses','MaoLink/platforms')) {
        $dir = Join-Path $full $name
        if (Test-Path -LiteralPath $dir) { Assert-PlainDirectory $dir }
    }
    foreach ($name in $inputs.Keys) {
        $file = Join-Path $full "MaoLink/$name"
        if ([IO.File]::Exists($file)) { [IO.File]::Delete($file) }
    }
    [IO.File]::Delete((Join-Path $full $archiveName))
    foreach ($name in @('MaoLink/core','MaoLink/licenses','MaoLink/platforms','MaoLink')) {
        $dir = Join-Path $full $name
        if ([IO.Directory]::Exists($dir)) { [IO.Directory]::Delete($dir, $false) }
    }
    [IO.Directory]::Delete($full, $false)
}

[void][IO.Directory]::CreateDirectory($dist)
Assert-PlainDirectory $dist
$dist = (Resolve-Path -LiteralPath $dist).ProviderPath
$stage = Join-Path $dist ('.native-stage-' + [guid]::NewGuid().ToString('N'))
$old = Join-Path $dist ('.native-old-' + [guid]::NewGuid().ToString('N'))
$target = Join-Path $dist $folderName
[void](New-Item -Path $stage -ItemType Directory)
try {
    New-PortableArchive $stage
    Assert-PortableArchive $stage $hashes
    $hadPrevious = Test-Path -LiteralPath $target
    if ($hadPrevious) {
        Assert-PortableArchive $target @{}
        [IO.Directory]::Move($target, $old)
    }
    try {
        [IO.Directory]::Move($stage, $target)
    } catch {
        if ($hadPrevious -and -not (Test-Path -LiteralPath $target)) { [IO.Directory]::Move($old, $target) }
        throw
    }
    Assert-PortableArchive $target $hashes
    if ($hadPrevious) { Remove-TemporaryDistribution $old }
    $zipPath = Join-Path $target $archiveName
    Write-Output (Join-Path $target 'MaoLink\MaoLink.exe')
    Write-Output $zipPath
    Write-Output "ZIP SHA-256 $(Get-DistributionHash $zipPath)"
} finally {
    if (Test-Path -LiteralPath $stage) { Remove-TemporaryDistribution $stage }
}
