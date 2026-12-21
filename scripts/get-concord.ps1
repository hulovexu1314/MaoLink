# Download only the pinned x64 Windows release and verify before deployment.
$ErrorActionPreference = 'Stop'
$name = 'concord-v0.1.1.3-x86_64-pc-windows-msvc.exe'
$expected = 'F1F4BDC92FA0B06CF4CD639998FE8493A400C2288C431529C981D642D58D674B'
$target = Join-Path $PSScriptRoot "../compat-upstream/$name"
if (Test-Path -LiteralPath $target) {
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -eq $expected) { return }
    throw "Unexpected existing file: $target"
}
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $target))
$temp = "$target.$([guid]::NewGuid().ToString('N')).part"
try {
    Invoke-WebRequest "https://github.com/concord-net/concord/releases/download/v0.1.1%2B3/$name" -OutFile $temp -UseBasicParsing
    if ((Get-FileHash -LiteralPath $temp -Algorithm SHA256).Hash -ne $expected) { throw "Unexpected Concord digest" }
    Move-Item -LiteralPath $temp -Destination $target
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
}
