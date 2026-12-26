#requires -Version 7.2
[CmdletBinding()]
param(
    [ValidateSet('all','universal','arm64-v8a','armeabi-v7a','x86_64')][string]$Target='all',
    [switch]$Fetch,
    [int]$Jobs=6,
    [ValidatePattern('^(?:[A-Za-z0-9][A-Za-z0-9_-]{0,39})?$')][string]$PackageLabel=''
)
$ErrorActionPreference='Stop'
if ($Jobs -lt 1) {throw 'Jobs must be positive'}
Get-Command cmake.exe,ninja.exe,tar.exe -ErrorAction Stop|Out-Null
$workspace=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$sourceName=Split-Path -Leaf $PSScriptRoot
$manifest=[xml](Get-Content -LiteralPath "$PSScriptRoot\android\app\src\main\AndroidManifest.xml" -Raw -Encoding utf8)
$version=$manifest.manifest.GetAttribute("versionName","http://schemas.android.com/apk/res/android")
if ($version -notmatch '^\d+\.\d+\.\d+$') {throw 'Invalid Android version'}
$cache=Join-Path $workspace 'work\maolink-build'
New-Item -ItemType Directory -Path $cache -Force|Out-Null
$abis=if ($Target -in 'all','universal') {@('arm64-v8a','armeabi-v7a','x86_64')} else {@($Target)}
$qtFor=@{'arm64-v8a'='arm64_v8a';'armeabi-v7a'='armv7';'x86_64'='x86_64'}
$qtNames=@($abis|ForEach-Object {$qtFor[$_]})
& "$PSScriptRoot\scripts\android-dependencies.ps1" -Cache $cache -QtNames $qtNames -Fetch:$Fetch

# aapt2 and some versions of CMake on Windows cannot handle a non-ASCII
# build path. Use a temporary drive alias and only detach the one we created.
$letter=@('V','W','X','Y','Z','U','T','S')|Where-Object {!(Get-PSDrive -Name $_ -ErrorAction SilentlyContinue)}|Select-Object -First 1
if (!$letter) {throw 'A free drive letter is needed to build the Android app'}
$drive=$letter+':'
$environment=@{}
foreach ($name in @('GOPATH','GOCACHE','GOTMPDIR','GOPROXY','GOOS','GOARCH','GOARM','CGO_ENABLED','CC','CXX','PATH','MAOLINK_LOCAL_STORE_PASSWORD')) {
    $environment[$name]=[Environment]::GetEnvironmentVariable($name,'Process')
}
subst.exe $drive $workspace
if ($LASTEXITCODE) {throw 'Cannot allocate a temporary ASCII build path'}
try {
    Push-Location "$drive\$sourceName"
    try {
        & "$PSScriptRoot\scripts\android-build.ps1" -Version $version -Target $Target -Abis $abis -QtFor $qtFor -Jobs $Jobs -Fetch:$Fetch -PackageLabel $PackageLabel
    } finally { Pop-Location }
} finally {
    foreach ($name in $environment.Keys) {[Environment]::SetEnvironmentVariable($name,$environment[$name],'Process')}
    subst.exe $drive /d
}
$suffix=if ($PackageLabel) { "-$PackageLabel" } else { "" }
Write-Host "MaoLink APK output: $PSScriptRoot\dist\$version-android$suffix"
