param(
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$evc  = Join-Path $root 'tools\evc4\bin'
$sdk  = Join-Path $root 'tools\cesdk\STANDARDSDK_420'
$src  = Join-Path $PSScriptRoot 'src'
$dist = Join-Path $PSScriptRoot 'dist'

New-Item -ItemType Directory -Force -Path $dist | Out-Null
$env:INCLUDE = (Join-Path $sdk 'Include\Armv4')
$env:LIB     = (Join-Path $sdk 'Lib\Armv4')
$env:Path    = $evc + ';' + $env:Path
Set-Location $src
$objs = @()
Get-ChildItem -Path $src -Filter *.c | ForEach-Object {
    $obj = [System.IO.Path]::ChangeExtension($_.Name, '.obj')
    if ($Clean -and (Test-Path $obj)) { Remove-Item $obj -Force }
    Write-Host ('compile ' + $_.Name)
    & clarm /nologo /c /DARM /W2 $_.Name
    if ($LASTEXITCODE -ne 0) { throw ('compile failed: ' + $_.Name) }
    $objs += $obj
}
if ($Clean) { Remove-Item (Join-Path $dist 'bpmgr.exe') -Force -ErrorAction SilentlyContinue }
Write-Host 'link bpmgr.exe'
$outExe = Join-Path $dist 'bpmgr.exe'
& link /nologo /subsystem:windowsce /machine:ARM /entry:WinMainCRTStartup $objs corelibc.lib coredll.lib /out:$outExe
if ($LASTEXITCODE -ne 0) { throw 'link failed' }
Set-Location $PSScriptRoot
Write-Host ('OK  ' + $outExe + '  ' + (Get-Item $outExe).Length + ' bytes')