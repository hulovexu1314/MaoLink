#requires -Version 7.2
# Reuse desktop artwork and the fixed-caption dictionary. All generated files
# live alongside the build cache, never alongside the editable source.
param([Parameter(Mandatory)][string]$Output, [Parameter(Mandatory)][string]$Qt)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$shared = Join-Path $root 'native'
$thirdParty = Join-Path $root '..\native-export\third_party'
$res = Join-Path $Output 'res'
$assets = Join-Path $Output 'assets'
foreach ($dir in 'drawable','drawable-nodpi') {
    New-Item -ItemType Directory -Path (Join-Path $res $dir) -Force | Out-Null
}
foreach ($dir in 'geo','licenses') {
    New-Item -ItemType Directory -Path (Join-Path $assets $dir) -Force | Out-Null
}
Copy-Item -LiteralPath "$shared\assets\brand.png" -Destination "$res\drawable-nodpi\brand.png"
Copy-Item -LiteralPath "$shared\flags.tsv","$shared\flags.png" -Destination $assets
Copy-Item -LiteralPath "$root\compat-upstream\geo\Country.mmdb","$root\compat-upstream\geo\geosite.dat" -Destination "$assets\geo"
foreach ($name in @('flag-icons','lucide','GPL-3.0','LGPL-3.0','Concord')) {
    Copy-Item -LiteralPath "$shared\licenses\$name.txt" -Destination "$assets\licenses\$name.txt"
}
Copy-Item -LiteralPath "$root\LICENSE" -Destination "$assets\licenses\MaoLink.txt"
Copy-Item -LiteralPath "$root\compat-upstream\LICENSE.mihomo.txt" -Destination "$assets\licenses\Mihomo.txt"
Copy-Item -LiteralPath "$thirdParty\nlohmann\LICENSE.MIT" -Destination "$assets\licenses\nlohmann-json.txt"
Copy-Item -LiteralPath "$thirdParty\yaml-cpp-yaml-cpp-0.9.0\LICENSE" -Destination "$assets\licenses\yaml-cpp.txt"
$report = Get-Content -LiteralPath "$Qt\sbom\qtbase-6.10.2.spdx.json" -Raw -Encoding utf8 | ConvertFrom-Json -Depth 25
$notices = @(
    'Qt Core 6.10.2 for Android (shared library)'
    'Copyright (C) The Qt Company Ltd. and other contributors.'
    'LGPL-3.0, see LGPL-3.0.txt and GPL-3.0.txt.'
    'https://code.qt.io/cgit/qt/qtbase.git/tag/?h=v6.10.2'
    'Third-party components reported by the Qt SDK (including optional features)'
    foreach ($package in $report.packages) {
        if ($package.name -match '^(Core_Attribution_|BundledPcre2)') {
            ''
            "$($package.name) $($package.versionInfo)"
            $package.copyrightText
            $package.licenseConcluded
            $package.downloadLocation
        }
    }
)
$notices | Set-Content -LiteralPath "$assets\licenses\Qt-Attributions.txt" -Encoding utf8NoBOM

function Get-VectorPath($shape) {
    $x = [double]$shape.x
    $y = [double]$shape.y
    switch ($shape.LocalName) {
        'path' { return $shape.d }
        'line' { return "M$($shape.x1),$($shape.y1) L$($shape.x2),$($shape.y2)" }
        'rect' {
            $w = [double]$shape.width
            $h = [double]$shape.height
            $r = [Math]::Min([double]$shape.rx,[Math]::Min($w,$h)/2)
            if ($r -le 0) { return "M$x,$y h$w v$h h-$w Z" }
            return "M$($x+$r),$y H$($x+$w-$r) Q$($x+$w),$y $($x+$w),$($y+$r) V$($y+$h-$r) Q$($x+$w),$($y+$h) $($x+$w-$r),$($y+$h) H$($x+$r) Q$x,$($y+$h) $x,$($y+$h-$r) V$($y+$r) Q$x,$y $($x+$r),$y Z"
        }
        { $_ -in @('circle','ellipse') } {
            $rx = [double]($shape.rx ?? $shape.r)
            $ry = [double]($shape.ry ?? $shape.r)
            $cx = [double]$shape.cx
            $cy = [double]$shape.cy
            return "M$($cx-$rx),$cy A$rx,$ry 0,1,0 $($cx+$rx),$cy A$rx,$ry 0,1,0 $($cx-$rx),$cy Z"
        }
        default { throw "Unsupported icon shape $($shape.LocalName)" }
    }
}

$icons = Get-Content -LiteralPath "$shared\icons.json" -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
foreach ($name in $icons.Keys) {
    [xml]$svg = $icons[$name]
    # Relative moves in two distinct SVG paths are relative to different
    # origins. Keep them separate in the Android vector as well.
    $paths = foreach ($node in $svg.svg.ChildNodes) {
        '<path android:pathData="' + (Get-VectorPath $node) + '" android:strokeColor="#FF000000" android:strokeWidth="1.85" android:strokeLineJoin="round" android:strokeLineCap="round" android:fillColor="#00000000"/>'
    }
    $vector = '<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="24dp" android:height="24dp" android:viewportWidth="24" android:viewportHeight="24">' +
        ($paths -join '') + '</vector>'
    Set-Content -LiteralPath "$res\drawable\ic_$($name.ToLowerInvariant()).xml" -Value $vector -Encoding utf8NoBOM
}

$dictionary = [ordered]@{}
foreach ($line in (Get-Content -LiteralPath "$shared\preferences.cpp" -Encoding utf8)) {
    if ($line -match '^\s*\{"(?<key>[^"]+)",\s*\{(?<values>".*")\}\},?\s*$') {
        $key = $Matches.key
        $values = ConvertFrom-Json ('[' + $Matches.values + ']')
        if ($values.Count -eq 6) { $dictionary[$key] = $values }
    }
}
if ($dictionary.Count -lt 50) { throw 'Missing desktop language data' }
$dictionary | ConvertTo-Json -Compress | Set-Content -LiteralPath "$assets\translations.json" -Encoding utf8NoBOM

$net = Get-Content -LiteralPath "$shared\net_tools.cpp" -Raw -Encoding utf8
$sites = foreach ($m in [regex]::Matches($net,'\{"([^"]+)",\s*"([a-z0-9.-]+)",\s*([12])\}')) {
    [ordered]@{name=$m.Groups[1].Value;host=$m.Groups[2].Value;group=[int]$m.Groups[3].Value}
}
if ($sites.Count -ne 36) { throw "Check desktop website list ($($sites.Count))" }
ConvertTo-Json -InputObject @($sites) -Compress | Set-Content -LiteralPath "$assets\sites.json" -Encoding utf8NoBOM
