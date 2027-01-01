# Install a Clotho release for this machine, from GitHub, into %USERPROFILE%\.clotho:
#
#   irm https://raw.githubusercontent.com/clotho-sim/clotho/main/install.ps1 | iex
#
# $env:CLOTHO_VERSION picks a release (default: the latest); $env:CLOTHO_HOME picks
# the directory. The archive is checked against the release's SHA256SUMS before
# anything is unpacked. $env:CLOTHO_BASE_URL (with CLOTHO_VERSION) fetches from
# elsewhere, a file:// directory included: the release workflow checks an archive
# this way before it publishes it.
$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 redraws its progress bar for every block it downloads,
# which makes a download many times slower, and may not offer TLS 1.2, which
# GitHub requires.
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$repo = 'clotho-sim/clotho'
$home_ = if ($env:CLOTHO_HOME) { $env:CLOTHO_HOME } else { Join-Path $env:USERPROFILE '.clotho' }

# Not `exit`: run as `irm ... | iex`, the script is the user's own session, which
# `exit` would close.
function Die([string]$what) {
    throw "clotho install: $what"
}

$arch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture
# Windows on Arm runs the x64 build under emulation.
if ($arch -ne 'X64' -and $arch -ne 'Arm64') { Die "no release for $arch" }
$platform = 'windows-x64'

$version = $env:CLOTHO_VERSION
if (-not $version) {
    $version = (Invoke-RestMethod "https://api.github.com/repos/$repo/releases/latest").tag_name
    if (-not $version) { Die 'could not find the latest release' }
}

$asset = "clotho-$version-$platform.zip"
$base = if ($env:CLOTHO_BASE_URL) { $env:CLOTHO_BASE_URL } else { "https://github.com/$repo/releases/download/$version" }
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ([System.IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Path $tmp | Out-Null
try {
    Write-Host "clotho install: $version for $platform"
    Invoke-WebRequest -UseBasicParsing -Uri "$base/$asset" -OutFile (Join-Path $tmp $asset)
    Invoke-WebRequest -UseBasicParsing -Uri "$base/SHA256SUMS" -OutFile (Join-Path $tmp 'SHA256SUMS')
    $want = $null
    foreach ($line in Get-Content (Join-Path $tmp 'SHA256SUMS')) {
        $parts = $line -split '\s+', 2
        if ($parts.Count -eq 2 -and $parts[1].TrimStart('*') -eq $asset) { $want = $parts[0].ToLower() }
    }
    if (-not $want) { Die "$asset is not listed in SHA256SUMS" }
    $got = (Get-FileHash -Algorithm SHA256 (Join-Path $tmp $asset)).Hash.ToLower()
    if ($got -ne $want) { Die "${asset}: checksum mismatch (expected $want, got $got)" }

    $dest = Join-Path $home_ "releases\$version"
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Path $dest | Out-Null
    Expand-Archive -Path (Join-Path $tmp $asset) -DestinationPath $tmp
    $unpacked = Join-Path $tmp "clotho-$version-$platform"
    Get-ChildItem $unpacked | Move-Item -Destination $dest
    # Files a script unpacks carry no mark of the web, so SmartScreen does not stop
    # them; Unblock-File clears one if the archive itself had it.
    Get-ChildItem -Recurse $dest | Unblock-File

    $bin = Join-Path $home_ 'bin'
    New-Item -ItemType Directory -Force -Path $bin | Out-Null
    Copy-Item -Force (Join-Path $dest 'bin\clotho.exe') (Join-Path $bin 'clotho.exe')
    # What a DPI DLL links against, at a path without the version. Older releases have none.
    $api = Join-Path $dest 'lib\libclotho_api.a'
    if (Test-Path $api) {
        $lib = Join-Path $home_ 'lib'
        New-Item -ItemType Directory -Force -Path $lib | Out-Null
        Copy-Item -Force $api (Join-Path $lib 'libclotho_api.a')
    }
    & (Join-Path $bin 'clotho.exe') --version | Out-Null
    if ($LASTEXITCODE -ne 0) { Die 'the installed clotho does not run' }

    $path = [Environment]::GetEnvironmentVariable('Path', 'User')
    if (($path -split ';') -notcontains $bin) {
        [Environment]::SetEnvironmentVariable('Path', "$bin;$path", 'User')
        Write-Host "clotho install: added $bin to your PATH; open a new terminal to use it"
    }
    Write-Host "clotho install: installed in $home_"
}
finally {
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
}
