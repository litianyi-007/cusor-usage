param(
    [switch]$Expanded,
    [switch]$Settings
)

$ErrorActionPreference = "Stop"
$WinDir = Split-Path -Parent $MyInvocation.MyCommand.Path
& (Join-Path $WinDir "build.ps1") -Config Release

$exe = Join-Path $WinDir "build\GGUsage.exe"
$argList = @()
if ($Expanded) { $argList += "--expanded" }
if ($Settings) { $argList += "--settings" }

if ($argList.Count -gt 0) {
    Start-Process -FilePath $exe -ArgumentList $argList
} else {
    Start-Process -FilePath $exe
}

Write-Host ""
Write-Host "已启动 GGUsage Windows 原生版（系统托盘 + 液态玻璃悬浮窗）。" -ForegroundColor Green
Write-Host "左键点击托盘图标可展开/折叠悬浮面板，右键打开深色托盘菜单，拖动悬浮条可自由定位并吸附屏幕边缘。"
