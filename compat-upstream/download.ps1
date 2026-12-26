#Requires -Version 7.2
<#
Run with pwsh -NoProfile -File .\download.ps1
Pinned upstream release: https://github.com/MetaCubeX/mihomo/releases/tag/v1.19.35
Published ZIP digest: https://github.com/MetaCubeX/mihomo/releases/expanded_assets/v1.19.35
Only -v and -h are run. Existing matching files are reused, never overwritten.
On a slow connection the official ZIP can also be placed beside this script
before running it. Both the published digest and the local hashes are checked.
#>
[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'This verification script requires Windows.' }

$tag = 'v1.19.35'
$stem = 'mihomo-windows-amd64-compatible'
$name = "$stem-$tag.zip"
$path = "/MetaCubeX/mihomo/releases/download/$tag/$name"
$assets = "https://github.com/MetaCubeX/mihomo/releases/expanded_assets/$tag"
$download = "https://github.com$path"
$zipHash = 'ef7dd4dfd66a3c0f89325b6a69a946ca0962f5419c2e35df70d64647cde5dc6a'
# Locally calculated from the verified release archive, not a second upstream signature.
$exeHash = 'c9fd94ddd922bbf0151d046f3b3db4f4be02da9f8bfc32cf288acde0cd507f27'
$archivePath = Join-Path $PSScriptRoot $name
$exePath = Join-Path $PSScriptRoot "$stem-$tag.exe"

function Assert-MihomoFile([string]$File, [string]$Expected) {
    $item = Get-Item -LiteralPath $File
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Not a regular file: $File"
    }
    if ((Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash -ne $Expected) {
        throw "Unexpected SHA-256. Refusing to use or replace $File"
    }
}

function Invoke-MihomoInfo([string]$Image, [ValidateSet('-v','-h')][string]$Flag) {
    Assert-MihomoFile $Image $exeHash
    $proc = [Diagnostics.Process]::new()
    try {
        $info = $proc.StartInfo
        $info.FileName = $Image
        $info.Arguments = $Flag
        $info.WorkingDirectory = $PSScriptRoot
        $info.UseShellExecute = $false
        $info.CreateNoWindow = $true
        $info.WindowStyle = 'Hidden'
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $info.Environment.Clear()
        $info.Environment['SystemRoot'] = $env:SystemRoot
        $info.Environment['USERPROFILE'] = $PSScriptRoot
        $info.Environment['TEMP'] = $PSScriptRoot
        $null = $proc.Start()
        $outTask = $proc.StandardOutput.ReadToEndAsync()
        $errTask = $proc.StandardError.ReadToEndAsync()
        if (-not $proc.WaitForExit(10000)) { $proc.Kill(); throw "Mihomo $Flag timed out" }
        if ($proc.ExitCode -ne 0) { throw "Mihomo $Flag exited with code $($proc.ExitCode)" }
        $output = $outTask.Result + $errTask.Result
        if ($Flag -eq '-v' -and -not $output.Contains("$tag windows amd64")) {
            throw 'Version or target mismatch'
        }
        Write-Output $output
    } finally { $proc.Dispose() }
}

$handler = [Net.Http.HttpClientHandler]::new()
$handler.AllowAutoRedirect = $false
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromMinutes(10)
$client.MaxResponseContentBufferSize = 64MB
$client.DefaultRequestHeaders.UserAgent.ParseAdd('MaoLink-Mihomo-Compatibility-Test/1.0')
try {
    # The public release asset list also works when the unauthenticated API is rate-limited.
    $index = $client.GetAsync($assets).GetAwaiter().GetResult()
    try {
        if ([int]$index.StatusCode -ne 200) { throw "GitHub release metadata unavailable: $([int]$index.StatusCode)" }
        $html = $index.Content.ReadAsStringAsync().GetAwaiter().GetResult()
    } finally { $index.Dispose() }
    $assetRow = @($html -split '</li>' | Where-Object { $_.Contains('href="' + $path + '"') })
    $marker = 'aria-label="Copy to clipboard digest for ' + $name + '"'
    if ($assetRow.Count -ne 1 -or -not $assetRow[0].Contains($marker) -or
        -not $assetRow[0].Contains('value="sha256:' + $zipHash + '"')) {
        throw 'Could not confirm the pinned asset name and digest on the official GitHub release.'
    }

    if (-not (Test-Path -LiteralPath $archivePath)) {
        $response = $client.GetAsync($download).GetAwaiter().GetResult()
        try {
            if ([int]$response.StatusCode -in 301,302,303,307,308) {
                $cdn = $response.Headers.Location
                if ($null -eq $cdn -or -not $cdn.IsAbsoluteUri -or $cdn.Scheme -ne 'https' -or
                    $cdn.Host -ne 'release-assets.githubusercontent.com' -or $cdn.Port -ne 443 -or $cdn.UserInfo) {
                    throw 'Unexpected GitHub release redirect'
                }
                $response.Dispose()
                $response = $client.GetAsync($cdn).GetAwaiter().GetResult()
            }
            if ([int]$response.StatusCode -ne 200) { throw "Release download failed: $([int]$response.StatusCode)" }
            $bytes = $response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
            if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)) -ne $zipHash) {
                throw 'Downloaded archive did not match the release digest.'
            }
            $file = [IO.File]::Open($archivePath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
            try { $file.Write($bytes, 0, $bytes.Length) } finally { $file.Dispose() }
        } finally { $response.Dispose() }
    }
} finally { $client.Dispose() }

Assert-MihomoFile $archivePath $zipHash
if (-not (Test-Path -LiteralPath $exePath)) {
    $zip = [IO.Compression.ZipFile]::OpenRead($archivePath)
    try {
        $entry = $zip.GetEntry("$stem.exe")
        if ($null -eq $entry -or $zip.Entries.Count -ne 1 -or $entry.Length -ne 61241856) {
            throw 'Unexpected archive contents.'
        }
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $exePath, $false)
    } finally { $zip.Dispose() }
}
Assert-MihomoFile $exePath $exeHash
Write-Output "Source: $download"
Write-Output "ZIP SHA256: $zipHash"
Write-Output "EXE SHA256: $exeHash"
Write-Output "Path: $exePath"
# The versioned upstream file is a build input. Even the CLI smoke tests
# run a short-named, verified copy, just like the release packages.
$probeDir = New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ('.probe-' + [guid]::NewGuid().ToString('N')))
$probe = Join-Path $probeDir.FullName 'mihomo.exe'
try {
    [IO.File]::Copy($exePath, $probe, $false)
    Invoke-MihomoInfo -Image $probe -Flag '-v'
    Invoke-MihomoInfo -Image $probe -Flag '-h'
} finally {
    [IO.File]::Delete($probe)
    [IO.Directory]::Delete($probeDir.FullName, $false)
}
