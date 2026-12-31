# Injects menu.dll into a running left4dead2.exe, but only if that exact process was started with -insecure.
$ErrorActionPreference = 'Stop'
$p = Get-CimInstance Win32_Process -Filter "Name='left4dead2.exe'"
if (-not $p) { throw "left4dead2.exe is not running" }
if (@($p).Count -ne 1) { throw "more than one left4dead2.exe; refusing" }
if ($p.CommandLine -notmatch '(^|\s)-insecure(\s|$)') { throw "left4dead2.exe (PID $($p.ProcessId)) was NOT started with -insecure; refusing to inject" }
$dir = Join-Path $PSScriptRoot 'out'
Write-Host "target PID $($p.ProcessId) has -insecure, injecting $dir\menu.dll"
& "$dir\injector.exe" $p.ProcessId "$dir\menu.dll" --confirm-insecure
exit $LASTEXITCODE
