# The Windows build workflow's set-up (.github/workflows/windows.yml): MSVC's x64 environment for Ninja, ccache, and the
# build directory build/ci configured (Ninja, MSVC, Release, WH40K_TEST_PCH=OFF). The environment is passed on to the
# job's later steps through GITHUB_ENV and GITHUB_PATH, and set in this process for the configure.
$ErrorActionPreference = 'Stop'

# MSVC: what vcvars64.bat sets or changes (PATH, INCLUDE, LIB, ...), so the later steps' logs stay short.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "No Visual Studio with the x64 C++ tools" }
Write-Host "Visual Studio at $vs"
$vars = cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set"
if ($LASTEXITCODE -ne 0) { throw "vcvars64.bat failed" }
foreach ($line in $vars) {
  if ($line -match '^([^=]+)=(.*)$' -and [Environment]::GetEnvironmentVariable($Matches[1]) -ne $Matches[2]) {
    "$($Matches[1])=$($Matches[2])" | Out-File -Append -Encoding utf8 $env:GITHUB_ENV
    [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2])
  }
}

# ccache, pinned with its SHA-256.
$name = "ccache-$env:CCACHE_VERSION-windows-x86_64"
$zip = Join-Path $env:RUNNER_TEMP 'ccache.zip'
Invoke-WebRequest "https://github.com/ccache/ccache/releases/download/v$env:CCACHE_VERSION/$name.zip" -OutFile $zip
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
if ($hash -ne $env:CCACHE_SHA256) { throw "ccache.zip's SHA-256 is $hash, not $env:CCACHE_SHA256" }
Expand-Archive $zip -DestinationPath $env:RUNNER_TEMP
$dir = Join-Path $env:RUNNER_TEMP $name
$dir | Out-File -Append -Encoding utf8 $env:GITHUB_PATH
$env:PATH = "$dir;$env:PATH"
ccache --version | Select-Object -First 1
(Get-Command ninja).Source
(Get-Command cl).Source

# cmake/Ccache.cmake puts ccache in front of cl (it finds it on PATH).
cmake -S . -B build/ci -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DWH40K_TEST_PCH=OFF
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
