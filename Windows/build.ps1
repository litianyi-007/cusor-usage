param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release",
    [switch]$SelfCheck,
    [switch]$Screenshots,
    [switch]$StopRunning,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$WinDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $WinDir "build"

$running = Get-Process GGUsage -ErrorAction SilentlyContinue
if ($running) {
    if ($StopRunning) {
        $running | Stop-Process -Force
        Start-Sleep -Milliseconds 300
    } else {
        Write-Warning "GGUsage.exe is currently running (PID: $($running.Id -join ', ')). Close it from the tray or re-run with -StopRunning if linking fails."
    }
}

if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
}

# Locate Visual Studio 2022/2019 vcvars64.bat
$vcvars = $null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        $cand = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path $cand) { $vcvars = $cand }
    }
}
if (-not $vcvars) {
    foreach ($p in @(
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    )) {
        if (Test-Path $p) { $vcvars = $p; break }
    }
}
if (-not $vcvars) {
    throw "Could not locate Visual Studio vcvars64.bat (C++ desktop workload required)."
}

Write-Host "==> Using MSVC environment: $vcvars" -ForegroundColor Cyan

$cmakeArgs = "-S `"$WinDir`" -B `"$BuildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Config"
$cmd = "`"$vcvars`" >nul && cmake $cmakeArgs && cmake --build `"$BuildDir`" --parallel"
& cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $BuildDir "GGUsage.exe"
if (-not (Test-Path $exe)) {
    throw "Build succeeded but $exe was not found."
}

$sizeKB = [Math]::Round((Get-Item $exe).Length / 1024, 1)
Write-Host "==> Built $exe ($sizeKB KB, $Config)" -ForegroundColor Green

function Invoke-CliTool([string]$ExePath, [string[]]$Arguments) {
    $tmpOut = [System.IO.Path]::GetTempFileName()
    try {
        $p = Start-Process -FilePath $ExePath -ArgumentList $Arguments -Wait -PassThru -NoNewWindow -RedirectStandardOutput $tmpOut
        $content = Get-Content -Path $tmpOut -Raw -Encoding UTF8 -ErrorAction SilentlyContinue
        if ($content) { Write-Host $content }
        return $p.ExitCode
    } finally {
        Remove-Item -Force $tmpOut -ErrorAction SilentlyContinue
    }
}

if ($SelfCheck) {
    Write-Host "==> Running --selfcheck ..." -ForegroundColor Cyan
    $rc = Invoke-CliTool $exe @("--selfcheck")
    if ($rc -ne 0) { exit $rc }
}

if ($Screenshots) {
    $outDir = Join-Path (Split-Path -Parent $WinDir) "docs\screenshots"
    Write-Host "==> Rendering Windows screenshots to $outDir ..." -ForegroundColor Cyan
    $rc = Invoke-CliTool $exe @("--screenshot", $outDir)
    if ($rc -ne 0) { exit $rc }
}
